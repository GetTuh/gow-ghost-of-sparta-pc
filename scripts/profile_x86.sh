#!/usr/bin/env bash
# Profile the port's CPU work on this machine, quietly: a native x86-64 build
# in a container (packaging/portmaster/Containerfile.profile), run with no
# window, no sound, software Vulkan and the lowest CPU and I/O priority. The
# handheld is still where speed is measured; this finds where the CPU time
# goes, with tools/perf/sampler.c (perf is not allowed in a rootless container).
#
#   scripts/profile_x86.sh build [--jobs N]          build/portmaster/x86 (default 4 jobs)
#   scripts/profile_x86.sh install <image.iso>       game data in build/portmaster/x86-data
#   scripts/profile_x86.sh run NAME SECONDS [START [VAR=value ...]]
#       plays the boat benchmark's scripted input for SECONDS, sampling the CPU from START seconds on (default 0), into
#       build/portmaster/profile-NAME.* (the report is profile-NAME.txt)
#
# PROFILE_CPUS=0.3 limits the run to that share of one core, to see the game
# as slow as a handheld runs it.
set -euo pipefail
source "$(dirname "$0")/common.sh"

work="$build_root/portmaster"
base_image="$("$repo_dir/scripts/build_portmaster.sh" --image-only | tail -1)"
image="localhost/sparta-profile:$(sha256sum "$repo_dir/packaging/portmaster/Containerfile.profile" | cut -c1-12)"
if ! podman image inspect "$image" > /dev/null 2>&1; then
    nice -n 19 podman build --build-arg "BASE=$base_image" -t "$image" \
        -f "$repo_dir/packaging/portmaster/Containerfile.profile" "$repo_dir/packaging/portmaster"
fi

in_container() {
    nice -n 19 ionice -c3 podman run --rm --userns=keep-id --security-opt label=disable \
        -v "$repo_dir:$repo_dir" -w "$repo_dir" \
        -e HOME="$work/home" -e CCACHE_DIR="$work/ccache" "$@"
}

case "${1:-}" in
build)
    jobs=4
    [[ "${2:-}" == --jobs ]] && jobs="$3"
    # MEMORY_WINDOW=1: the guest memory window (PSPRECOMP_AOT_MEMORY_WINDOW), in a build directory of its own.
    suffix=""; extra=""
    [[ "${MEMORY_WINDOW:-0}" == 1 ]] && suffix="-window" && extra="-DPSPRECOMP_AOT_MEMORY_WINDOW=ON"
    in_container "$image" bash -c "
        set -e
        unset PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
        CC=clang-19 CXX=clang++-19 cmake -S . -B '$work/x86$suffix' -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DPORTABLEKIT_FFMPEG=system -DPSPRECOMP_GENERATED_JOBS=$jobs $extra > '$work/x86-configure.log'
        grep -q 'SpartaNative: Vulkan renderer enabled' '$work/x86-configure.log'
        cmake --build '$work/x86$suffix' --target SpartaNative -j $jobs"
    ;;
install)
    image_path="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
    mkdir -p "$work/x86-data"
    in_container -e SPARTA_DATA_DIR="$work/x86-data" "$image" \
        "$work/x86/bin/SpartaNative" --install "$image_path" --in-place
    ;;
run)
    name="$2"; seconds="$3"; start="${4:-0}"
    shift 4 2> /dev/null || shift $#
    env_args=()
    for v in "$@"; do env_args+=(-e "$v"); done
    in_container "$image" clang-19 -O2 -shared -fPIC -o "$work/libsampler-x86.so" "$repo_dir/tools/perf/sampler.c" -lrt -ldl -lpthread
    rm -f "$work/profile-$name".*
    cpus=()
    [[ -n "${PROFILE_CPUS:-}" ]] && cpus=(--cpus "$PROFILE_CPUS")
    in_container "${cpus[@]}" -e SPARTA_DATA_DIR="$work/x86-data" -e SDL_VIDEO_DRIVER=offscreen -e SDL_AUDIO_DRIVER=dummy \
        -e SPARTA_NO_AUDIO=1 -e SPARTA_NO_LAUNCHER=1 -e SPARTA_PERF=log -e SPARTA_FRAME_SKIP=0 \
        -e SPARTA_INTERNAL_SCALE=1 -e SPARTA_HALF_RATE=1 -e SPARTA_MOVIE_SKIP=1 \
        -e "SPARTA_INPUT_SCRIPT=900:pad a;1200:pad a;1500:pad a;1800:pad a;2100:pad a;2600:pad start" \
        -e SAMPLER_OUT="$work/profile-$name" -e SAMPLER_PROGRAM=SpartaNative \
        -e SAMPLER_START="$start" -e SAMPLER_SECONDS="$((seconds - start - 2))" \
        "${env_args[@]}" "$image" bash -c "
        LD_PRELOAD='$work/libsampler-x86.so' stdbuf -oL '$work/x86/bin/SpartaNative' --play > '$work/profile-$name.log' 2>&1 &
        pid=\$!
        sleep $seconds
        kill \$pid 2> /dev/null; sleep 2; kill -9 \$pid 2> /dev/null || true"
    echo "log: $work/profile-$name.log"
    [[ -f "$work/profile-$name.samples" ]] && in_container -e LLVM_NM=llvm-nm-19 "$image" python3 -I \
        "$repo_dir/tools/perf/sampler_report.py" "$work/profile-$name" "$work/x86/bin/SpartaNative" \
        > "$work/profile-$name.txt" && echo "profile: $work/profile-$name.txt"
    ;;
*)
    sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'
    exit 2
    ;;
esac
