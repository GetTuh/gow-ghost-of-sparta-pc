# Lessons learned

The few things that mattered most in porting *Ghost of Sparta* with PortableKit, kept short for the next PSP God of War (or any PSP game on this framework). Details and numbers are in [PERFORMANCE.md](PERFORMANCE.md).

## What made the biggest difference

On the TrimUI Smart Pro (4× Cortex-A53, PowerVR GE8300), in the first fight, roughly in order of effect:

| Change | Effect |
| --- | --- |
| Free RAM on the device (250 MB of stale archives in a RAM-backed `/tmp`) | Multi-second hitches gone. Check `free` before benchmarking anything. |
| PGO (`scripts/build_portmaster.sh --pgo-generate` / `--pgo-use`) | +17% fps. Re-record the profile after any change to the generated code's shape: a stale one quietly loses most of the next gain. Keep value profiling off (`-mllvm -disable-vp=true`). |
| Cold, out-of-line slow paths for guest memory (`PSPRECOMP_AOT_COLD_SLOW_PATHS`) | Game thread 55.5 → 43.6 ms a frame |
| Guest memory as one host window (`PSPRECOMP_AOT_MEMORY_WINDOW`, Linux) | Game thread 40.3 → 33.6 ms: every guest load and store is one host load or store, with no compare or call |
| Function copies (`psp_recomp --function-copies`): small functions called from other units get their own C++ function, without the unit's prologue and dispatcher | Game thread ~37.6 → ~33.8 ms. Unit entries were ~18% of game-code time; a profile by offset from the entry function found it. Leave out functions whose copy would add runtime dispatches: they move the scheduler's thread switches. |
| Copy a draw's GE state only when it changed (PortableKit 9ba788a) | +0.8 fps. Found by counting `memcpy` bytes by caller with an `LD_PRELOAD` shim on the PC: cheaper and more exact than guessing from a profile. |
| `mul.s` as a plain multiply on AArch64 (PortableKit 898a8f0) | Game thread ~−2 ms. An emulated corner case (inf × 0 → 0x7FC00000) that the target CPU already gives: check such guards against the real hardware with a ten-line test. |
| Measure what one GPU pass costs with a tiny standalone Vulkan test | On the PowerVR GE8300 a pass costs ~0.5 ms whatever its size, and a copy between passes 0.25–0.5 ms: pass and copy counts matter, bandwidth tricks (DONT_CARE, smaller areas) do not. A day of guessing saved. |
| Self-sampling through a feedback loop instead of a copy (`VK_EXT_attachment_feedback_loop_layout`) | GPU ~−1.5 ms. On older Linux loaders get Vulkan 1.1 entry points through `vkGetInstanceProcAddr`: a direct call links on the PC and fails to start on the device. |
| Check a GPU trick for correctness on the device, not just speed | Barriers inside one render pass made a twelve-pass chain 7× faster on the GE8300, and wrong: the driver ignores them, and a read-back test showed stale tiles. Timing alone would have shipped a broken picture. |
| Time a GPU microbenchmark beside a CPU memory copier too | On the Smart Pro a saturated memory bus doubles every GPU pass: the in-game pass costs (1–4 ms) were contention, not the driver. CPU memory traffic is a GPU cost on shared-memory devices. |
| Guest word accesses of their own type (`PSPRECOMP_AOT_TYPED_GUEST_MEMORY`) | Game thread ~−2 ms: the compiler keeps guest registers in host registers. This is what "registers in locals" was after, for free. Type only words: mixed-width guest accesses to the same bytes must alias. **An aliasing change can pass the PC byte check and still crash on the device**: run a full fight on the console. |
| Memory window over all 4 GiB, mirrored (`PSPRECOMP_AOT_MIRRORED_WINDOW`) | Game thread ~−0.9 ms: no mask on any guest address. Read the hot code's disassembly; per-access instructions add up. |
| Display lists on their own thread (`SPARTA_PARALLEL_LISTS=1`) | 13 → 15.5 fps at the time |
| Frame submit on its own thread (`SPARTA_SUBMIT_THREAD=1`) | The PowerVR driver blocks ~20 ms in `vkQueueSubmit`; this hides it |
| Fewer render passes (extract-ahead copies) | GPU 36 → 33 ms. On a tiler each pass costs ~1.1 ms whatever its size. |
| Shader variants (specialization constants for the fragment and vertex shaders) | GPU 34 → 29.5 ms |
| Precise image barriers (each layout change waits only for the stages it needs, not all commands) | GPU 38.4 → 32.6 ms. Full barriers serialize a tiler's passes. |
| Fewer barriers: one batched barrier around a target's extracts, and no restore-then-sample round trips (PortableKit bfca9ea, 6dc91e4) | GPU 25.7 → 23.8 ms, fps 28.7 → 29.8. On the GE8300 every `vkCmdPipelineBarrier` drains the GPU (~0.17 ms) whatever it covers: trace every barrier in a frame (a printf in `transition()`) and count them, as with passes. |
| The window's picture drawn in one render pass instead of clear + blit + a load/store pass for opaque alpha and the interface (PortableKit c5c82a9) | 29.5 → 31.3 fps, game thread 26.8 → 25.3 ms. The present is outside the GPU timer, so look at fps: three full-screen passes over a 1280×720 image were bus traffic the game thread paid for. |

## Fixes worth knowing

- **Black boxes and triangles on the panel:** the display engine blends the plane by per-pixel alpha, and the GE's alpha is PSP stencil. Fixed with an opaque alpha pass before present (`SPARTA_OPAQUE_PRESENT=0` turns it off).
- **Staircase tearing in the intro:** the PowerVR driver ignores the acquire and present semaphores on a `VK_KHR_display` plane. Wait on an acquire fence and on the frame's fence before present (costs ~1 fps).
- **Menu freeze with the submit thread:** a Vulkan queue must not be used from two threads at once. Drain the submit thread before anything else touches the queue, including ImGui's texture upload.
- **Internal scale "auto"** takes the GPU from ~20 to ~95 ms a frame on a 1280×720 panel. Force 1× on small devices.
- **Waits on the emulation thread starve the game:** a GE sync must wait as a kernel host wait, not a spin on the game's thread.
- **A slowdown that grows until the device stops answering is memory.** On the Smart Pro the PowerVR driver leaked kernel memory with every GPU timestamp query (330 KB/s), invisible in the process's RSS: only `SUnreclaim` in /proc/meminfo grew. Watch MemAvailable over a few minutes of play, then /proc/slabinfo, and switch parts of the frame off one at a time.

## What did not pay (don't retry without a new reason)

- **Guest registers in C++ locals** (`tools/perf/register_locals.py`), tried three times including with the memory window: static instruction counts drop up to 25%, but run time doesn't change. Static counts mislead.
- **CPU-side cache of decoded vertices:** exact, but saves about what it costs. Skinning is the expensive part.
- **Pinning threads to cores, a higher CPU clock** (2.0 GHz): almost nothing.
- **Wider function copies** that duplicate same-unit callees into each copy: more calls covered, but the larger code was slower on the A53. Code size matters there.
- **A render thread** without a submit thread: correct, no gain on its own.
- **A higher priority for the game thread** (nice -10): 32.1 against 31.4 fps, within the noise between identical runs.
- **Predicting each pass's render area** from the last frame: no change (31.5 against 31.5 fps).
- **Native replacements for hot game functions:** a fight profile per guest function (a build with `-gline-tables-only` for the generated units, then each sample's source line mapped to its `L_XXXXXXXX` label) finds no hot loop. The top 10 game functions are 16% of the game thread, the top 100 are 45%, and the hottest is 2.9%. They are object-list walks, flag tests, virtual calls and a 3x3 matrix multiply (1.2%). Rewriting functions by hand cannot pay off when the time is spread this thin.

## How to work

- **Short console runs (2026-12-10):** the opening screens run fast, so input-script frames are not seconds. Ghost of Sparta: cross at frames 900 (title), 1140 (New Game), 1200 (Normal), Start at 1380 (skips the movie), cross every 60 frames from 1440; the fight is under way by 1560. 60 s runs give ~30 s of fight numbers. Read the frames off a log (draw counts per second show menu, movie and fight) instead of guessing seconds.
- **Reboot the device before a benchmark series.** After hours of runs the Smart Pro ran the same build at 22 fps; freshly booted, 28.5 fps (not heat; most likely zombie shells from polling its remote terminal: poll rarely, run series on the device). Compare builds only within one series, alternating.
- **Compare like with like.** Run the old and new builds back to back, the same binary with an off switch where possible. A warm device (65 °C+) loses ~1 fps, and single runs vary by ±1 fps.
- **Correctness first, on the PC.** A scripted run with captures every N frames plus an audio dump (`SPARTA_AUDIO_DUMP`) must be byte-identical with and without the change. The game is deterministic there, so any difference is a bug: it caught a code-rewrite bug that looked fine on screen.
- **GPU synchronization:** run the PC build under `VK_LAYER_KHRONOS_validation` with synchronization validation (`VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true`). Plant a deliberate hazard once to prove the layer is really checking.
- **Profile on the device** with `tools/perf/sampler.c` (LD_PRELOAD) and `sampler_report.py`. The PC's profile shape is different.
- **Trace before guessing:** `SPARTA_TRACE_GPU_PASSES=1` (GPU time per pass and the gaps), `SPARTA_TRACE_PASSES=1` (why each pass ends), `SPARTA_TRACE_STALLS=1` (where the CPU waits).
- **Device hygiene:** every Remote Terminal call leaves a zombie shell (thousands lag the console until a reboot). Batch commands. Never leave a test build installed as `Sparta`. Put a time limit on every wait.
- **Know the ceiling.** PPSSPP on the same device gives 11–14 fps in game; the port is ahead of it, so the hardware sets the limit.
- Prefetching ahead in the framebuffer snapshot (one word per 256 bytes): slower on the Smart Pro (27.2 vs 27.6 fps over three pairs). Measure each "obvious" memory trick on the device.
- Tried again on 2026-12-10 with the texture key and the target comparison too: the profile share fell, fps did not (33.6 vs 33.8 over three pairs). A smaller profile share on a thread that is not the limit is not a gain. Read this list before redoing something "obvious".
- **The game thread's code is near the A53's limit** (2026-12-10): registers, large pages and PGO are exhausted, the time is flat over thousands of functions, and the list thread is nearly as busy. Long-session drops are thermal throttling (1.0–1.4 GHz at ~80 °C), not code.
