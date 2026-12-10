#!/usr/bin/env bash
# Builds SpartaNative for Linux on 64-bit ARM and stages it with the libraries
# it needs, inside the container scripts/build_portmaster.sh starts.
#
# Environment: PORTMASTER_GAME (the checkout), PORTMASTER_WORK (the work
# directory), PORTMASTER_JOBS (parallel jobs).
set -euo pipefail

repo_dir="${PORTMASTER_GAME:?}"
work="${PORTMASTER_WORK:?}"
jobs="${PORTMASTER_JOBS:-4}"
pgo="${PORTMASTER_PGO:-}"
build="$work/build"
stage_root="$work/stage"
pgo_flags=""
if [[ "$pgo" == generate ]]; then
    build="$work/build-pgo-gen"
    stage_root="$work/stage-pgo-gen"
    # No value profiling: it calls the runtime at every indirect call, which
    # recompiled code makes constantly, and slowed the game to a crawl.
    pgo_flags="-fprofile-generate -mllvm -disable-vp=true -resource-dir=${PORTMASTER_PGO_RESOURCE_DIR:?}"
elif [[ -n "$pgo" ]]; then
    [[ -f "$pgo" ]] || { echo "error: no profile $pgo" >&2; exit 1; }
    pgo_flags="-fprofile-use=$pgo -mllvm -disable-vp=true -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date"
fi
stage="$stage_root/sparta"
sysroot=/opt/sysroot
deps="$sysroot/usr/local/lib"

step() { printf '\n=== %s\n' "$*"; }
fail() { echo "error: $*" >&2; exit 1; }

step "Configuring SpartaNative for aarch64"
if ls "$repo_dir"/generated/*.cpp > /dev/null 2>&1; then
    echo "generated/ has $(ls "$repo_dir"/generated/*.cpp | wc -l) units: building the recompiled game"
else
    echo "no generated/: building an interpreter-only program (for device checks, not for playing)"
fi
cmake -S "$repo_dir" -B "$build" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/opt/cross/aarch64-linux.cmake \
    -DCMAKE_BUILD_TYPE=Release \
    -DPORTABLEKIT_RELEASE=ON \
    -DPORTABLEKIT_FFMPEG=system \
    -DPSPRECOMP_GENERATED_JOBS="$jobs" \
    -DPSPRECOMP_AOT_COLD_SLOW_PATHS=ON \
    -DPSPRECOMP_AOT_ASSUME_NO_WRITE_WATCH=ON \
    -DPSPRECOMP_AOT_MEMORY_WINDOW="${MEMORY_WINDOW:-ON}" \
    -DPSPRECOMP_GENERATED_OPT_LEVEL="${GENERATED_OPT:-2}" \
    -DPSPRECOMP_AOT_PRESERVE_NONE="${PRESERVE_NONE:-ON}" \
    -DPSPRECOMP_AOT_MIRRORED_WINDOW="${MIRRORED_WINDOW:-ON}" \
    -DPSPRECOMP_AOT_TYPED_GUEST_MEMORY="${TYPED_GUEST_MEMORY:-ON}" \
    -DPSPRECOMP_AOT_PRODUCTION_FASTPATHS=ON -DPORTMASTER_PGO_FLAGS="$pgo_flags" \
    -DCMAKE_PROJECT_Sparta_INCLUDE="$repo_dir/packaging/portmaster/pgo.cmake" | tee "$work/configure.log"
# A build without the renderer or without music would configure fine; refuse it.
for feature in "SpartaNative: Vulkan renderer enabled" "from the system; music and movies enabled"; do
    grep -q "$feature" "$work/configure.log" || fail "configure did not report '$feature'"
done

step "Building SpartaNative"
cmake --build "$build" --target SpartaNative -j "$jobs"

step "Staging"
rm -rf "$stage"
mkdir -p "$stage/lib" "$stage/licenses"
install -m 755 "$build/bin/SpartaNative" "$stage/Sparta"
llvm-strip-19 --strip-unneeded "$stage/Sparta"

# The libraries built into the container that the program needs, directly or
# through each other, under the names the loader looks for. Everything else
# comes from the device.
needed() { llvm-readelf-19 -d "$1" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'; }
pending=("$stage/Sparta")
while [[ ${#pending[@]} -gt 0 ]]; do
    current="${pending[0]}"
    pending=("${pending[@]:1}")
    for soname in $(needed "$current"); do
        [[ -e "$stage/lib/$soname" || ! -e "$deps/$soname" ]] && continue
        cp -L "$deps/$soname" "$stage/lib/$soname"
        chmod 644 "$stage/lib/$soname"
        llvm-strip-19 --strip-unneeded "$stage/lib/$soname"
        pending+=("$stage/lib/$soname")
    done
done

install -m 755 "$repo_dir/packaging/portmaster/run_on_device.sh" "$stage/run.sh"
# The pipelines seen while the game was played on a Smart Pro: made in the
# background from the first run on, instead of when each first appears. The
# compiled cache is only used by the same GPU and driver (PowerVR GE8300 on a
# TrimUI Smart Pro); other devices compile from the list.
cp "$repo_dir/packaging/portmaster/pipeline_keys.bin" "$stage/pipeline_keys.bin"
cp "$repo_dir/packaging/portmaster/pipeline_cache.bin" "$stage/pipeline_cache.bin"
cp "$repo_dir/LICENSE" "$stage/licenses/Sparta-LICENSE.txt"
cp "$repo_dir/portablekit/LICENSE" "$stage/licenses/PortableKit-LICENSE.txt"
cp "$repo_dir/packaging/THIRD_PARTY_NOTICES.md" "$stage/licenses/THIRD_PARTY_NOTICES.md"
cp "$deps/SDL3-LICENSE.txt" "$deps/FFmpeg-COPYING.LGPLv2.1.txt" "$deps/FFmpeg-SOURCE.txt" "$stage/licenses/"
cp "$repo_dir/portablekit/third_party/imgui/LICENSE.txt" "$stage/licenses/DearImGui-LICENSE.txt"
cp "$repo_dir/portablekit/third_party/tiny_aes/UNLICENSE" "$stage/licenses/tiny-AES-c-UNLICENSE.txt"
cp "$repo_dir/portablekit/third_party/xxhash/LICENSE" "$stage/licenses/xxHash-LICENSE.txt"

step "Checking the staged program"
file "$stage/Sparta" | grep -q 'ARM aarch64' || fail "the program is not an aarch64 executable"
for lib in libSDL3.so.0 libavcodec.so.61 libavutil.so.59; do
    [[ -f "$stage/lib/$lib" ]] || fail "$lib is not staged"
done
# The C++ runtime is inside the program; no libstdc++ or libc++ may be needed.
for binary in "$stage/Sparta" "$stage"/lib/*.so*; do
    if needed "$binary" | grep -qE '^lib(std)?c\+\+'; then fail "$binary needs a shared C++ runtime"; fi
done
echo "Libraries the device must provide:"
for binary in "$stage/Sparta" "$stage"/lib/*.so*; do needed "$binary"; done |
    sort -u | while read -r soname; do [[ -e "$stage/lib/$soname" ]] || echo "  $soname"; done
glibc_floor="$(for binary in "$stage/Sparta" "$stage"/lib/*.so*; do llvm-readelf-19 -V "$binary"; done |
    grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
echo "Newest glibc symbol version needed: $glibc_floor"
echo "$glibc_floor" > "$stage_root/glibc-floor.txt"
du -sh "$stage"
