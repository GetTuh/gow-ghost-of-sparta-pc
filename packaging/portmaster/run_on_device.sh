#!/bin/sh
# Starts the staged build on a handheld from a terminal, for testing before
# the PortMaster package exists:
#
#   ./run.sh --install /path/to/image.iso --in-place   (once)
#   ./run.sh [seconds]
#
# The game's data stays in data/ beside this script. With a number, the game
# is stopped after that many seconds.
here="$(cd "$(dirname "$0")" && pwd)"
export LD_LIBRARY_PATH="$here/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SPARTA_DATA_DIR="$here/data"
# No window system: SDL keeps events and the gamepad, Vulkan draws on the
# panel itself.
export SDL_VIDEO_DRIVER=offscreen
export SPARTA_VULKAN_DISPLAY=1
# A Cortex-A53 cannot hold the game's 60 frames a second: record Vulkan on a
# thread of its own (the driver spends much of its time in the kernel), let
# the game's clock follow real time so it drops frames as on a PSP instead of
# slowing down. Each can be overridden. Limit to 30 fps is left to the
# menu: setting SPARTA_HALF_RATE here would lock that row.
export SPARTA_RENDER_THREAD="${SPARTA_RENDER_THREAD:-1}"
export SPARTA_CATCH_UP="${SPARTA_CATCH_UP:-1}"
# The frame's submit and present on a thread of their own: the PowerVR driver
# blocks in vkQueueSubmit for about half a frame, which then overlaps the
# recording of the next one (first fight 24.3 to 24.6 fps).
export SPARTA_SUBMIT_THREAD="${SPARTA_SUBMIT_THREAD:-1}"
# Display lists on a thread of their own, beside the game: every benchmark
# and play test on the Smart Pro runs this way. The black triangles once
# blamed on it were the display blending by the picture's alpha, since fixed.
# 0 runs them on the game's thread.
export SPARTA_PARALLEL_LISTS="${SPARTA_PARALLEL_LISTS:-1}"
# The PSP's own resolution: "auto" picks a multiple of it for the 1280x720
# panel, which this GPU cannot draw in time.
export SPARTA_INTERNAL_SCALE="${SPARTA_INTERNAL_SCALE:-1}"
mkdir -p "$SPARTA_DATA_DIR"
cd "$here" || exit 1
case "$1" in
    --*) exec ./Sparta "$@" ;;
esac
if [ -n "$1" ]; then
    ./Sparta --play &
    pid=$!
    sleep "$1"
    kill "$pid" 2>/dev/null
    sleep 2
    kill -9 "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
    exit 0
fi
exec ./Sparta --play
