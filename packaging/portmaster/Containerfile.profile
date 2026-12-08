# A native x86-64 build of the port for profiling on the build machine, next
# to the PortMaster cross-build: the CPU-side hot spots (recompiled code,
# display lists, the renderer's CPU work) show up here in seconds with perf,
# then a short run on the handheld confirms a change.
#
# Draws with Mesa's software Vulkan (lavapipe) through SDL's offscreen video
# driver: no window, and the machine's own GPU is left alone. GPU timings from
# it mean nothing; the handheld is where those are measured.
#
#   scripts/profile_x86.sh builds and runs it.
ARG BASE
FROM ${BASE}
RUN apt-get update && apt-get install -y --no-install-recommends \
        clang-19 libsdl3-dev libvulkan-dev mesa-vulkan-drivers libavcodec-dev libavutil-dev linux-perf \
    && rm -rf /var/lib/apt/lists/*
ENV LP_NUM_THREADS=1 VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json
