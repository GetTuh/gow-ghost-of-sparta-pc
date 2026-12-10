#!/usr/bin/env bash
# Cross-build the port for PortMaster: Linux on 64-bit ARM, tuned for the
# TrimUI Smart Pro's Cortex-A53.
#
#   scripts/build_portmaster.sh [--jobs N] [--image-only]
#
# Builds the build container from packaging/portmaster/Containerfile the first
# time (about half an hour: it builds libc++, SDL3 and FFmpeg for arm64), then
# builds SpartaNative in it and stages it with its libraries in
# build/portmaster/stage/sparta/.
#
# With the recompiled game code in generated/ (scripts/generate.sh), this
# compiles all of it, which takes hours the first time. Without it, the
# program runs the game in the interpreter: far too slow to play, but built in
# minutes, which is enough to check the display, Vulkan, sound and input on a
# device.
#
# Needs podman (or docker). Nothing is installed on this machine.
#
#   --jobs N      parallel compile jobs (default: the number of CPUs)
#   --image-only  build the container and stop
#   --pgo-generate  build a program that records a profile of the code it
#                 runs (profile-guided optimization), in
#                 build/portmaster/build-pgo-gen and stage-pgo-gen. Run it with
#                 LLVM_PROFILE_FILE set and end it with the input script's
#                 quit: the profile is written as the program exits. Merge the
#                 .profraw files with llvm-profdata-19 merge, in the container.
#   --pgo-use FILE  build with that merged profile (a path in this checkout)
set -euo pipefail
source "$(dirname "$0")/common.sh"

jobs="$(nproc)"
image_only=0
pgo=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --jobs) jobs="${2:?--jobs needs a value}"; shift 2 ;;
        --image-only) image_only=1; shift ;;
        --pgo-generate) pgo=generate; shift ;;
        --pgo-use) pgo="$(realpath "${2:?--pgo-use needs a file}")"; shift 2 ;;
        -h|--help) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        *) echo "unknown option $1" >&2; exit 2 ;;
    esac
done

kit_dir="$repo_dir/portablekit"
packaging="$repo_dir/packaging/portmaster"
work="$build_root/portmaster"
[[ -f "$kit_dir/packaging/sources.sh" ]] ||
    { echo "error: portablekit is not checked out; run git submodule update --init" >&2; exit 1; }
# shellcheck source=../portablekit/packaging/sources.sh
source "$kit_dir/packaging/sources.sh"

if command -v podman > /dev/null; then container=podman
elif command -v docker > /dev/null; then container=docker
else echo "error: podman or docker is needed" >&2; exit 1; fi

# The FFmpeg release and configuration PortableKit pins, read as
# portablekit/scripts/release_linux.sh reads them.
ffmpeg_cmake="$kit_dir/cmake/FFmpeg.cmake"
cmake_value() { sed -n "s/^set($1 \(.*\))\$/\1/p" "$ffmpeg_cmake" | head -1; }
FFMPEG_VERSION="$(cmake_value PORTABLEKIT_FFMPEG_VERSION)"
FFMPEG_SHA256="$(cmake_value PORTABLEKIT_FFMPEG_SHA256)"
FFMPEG_FLAGS="$(sed -n '/^set(PORTABLEKIT_FFMPEG_CONFIGURE_FLAGS/,/)/p' "$ffmpeg_cmake" |
    sed 's/^set(PORTABLEKIT_FFMPEG_CONFIGURE_FLAGS//; s/)$//' | tr -s ' \n' ' ' | sed 's/^ //; s/ $//')"
[[ -n "$FFMPEG_VERSION" && -n "$FFMPEG_SHA256" && -n "$FFMPEG_FLAGS" ]] ||
    { echo "error: cannot read the FFmpeg pins from $ffmpeg_cmake" >&2; exit 1; }

build_args=(
    --build-arg "VULKAN_HEADERS_URL=$VULKAN_HEADERS_URL"
    --build-arg "VULKAN_HEADERS_SHA256=$VULKAN_HEADERS_SHA256"
    --build-arg "SDL3_VERSION=$SDL3_VERSION"
    --build-arg "SDL3_URL=$SDL3_URL"
    --build-arg "SDL3_SHA256=$SDL3_SHA256"
    --build-arg "FFMPEG_VERSION=$FFMPEG_VERSION"
    --build-arg "FFMPEG_SHA256=$FFMPEG_SHA256"
    --build-arg "FFMPEG_FLAGS=$FFMPEG_FLAGS"
)
# The image is named after everything it is built from, so a change to the
# Containerfile, the toolchain or a pin builds a new one.
image_hash="$( { cat "$packaging/Containerfile" "$packaging/aarch64-linux.cmake"; printf '%s\n' "${build_args[@]}"; } |
    sha256sum | cut -c1-12)"
image="localhost/sparta-portmaster-sdk:$image_hash"

if ! "$container" image inspect "$image" > /dev/null 2>&1; then
    echo "=== Building the build container $image"
    "$container" build "${build_args[@]}" -t "$image" -f "$packaging/Containerfile" "$packaging"
fi
[[ $image_only -eq 1 ]] && { echo "$image"; exit 0; }

user_args=(--user "$(id -u):$(id -g)")
[[ "$container" == podman ]] && user_args=(--userns=keep-id)

# The aarch64 profile runtime --pgo-generate links, built once.
pgo_runtime="$work/pgo/rt"
if [[ "$pgo" == generate && ! -f "$pgo_runtime/lib/linux/libclang_rt.profile-aarch64.a" ]]; then
    llvm_arg() { sed -n "s/^ARG $1=\(.*\)\$/\1/p" "$packaging/Containerfile" | head -1; }
    mkdir -p "$work/pgo"
    "$container" run --rm "${user_args[@]}" --security-opt label=disable -v "$repo_dir:$repo_dir" -w "$repo_dir" \
        "$image" bash "$packaging/build_profile_runtime.sh" "$pgo_runtime" \
        "$(llvm_arg LLVM_VERSION)" "$(llvm_arg LLVM_SHA256)"
fi

mkdir -p "$work/home"
"$container" run --rm "${user_args[@]}" --security-opt label=disable \
    -v "$repo_dir:$repo_dir" -w "$repo_dir" \
    -e HOME="$work/home" -e CCACHE_DIR="$work/ccache" \
    -e PORTMASTER_WORK="$work" -e PORTMASTER_JOBS="$jobs" -e PORTMASTER_GAME="$repo_dir" \
    -e MEMORY_WINDOW="${MEMORY_WINDOW:-ON}" -e GENERATED_OPT="${GENERATED_OPT:-2}" -e PRESERVE_NONE="${PRESERVE_NONE:-ON}" -e MIRRORED_WINDOW="${MIRRORED_WINDOW:-ON}" -e TYPED_GUEST_MEMORY="${TYPED_GUEST_MEMORY:-ON}" -e PORTMASTER_PGO="$pgo" -e PORTMASTER_PGO_RESOURCE_DIR="$pgo_runtime" \
    "$image" bash "$packaging/build_in_container.sh"
