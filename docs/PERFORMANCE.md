# Performance work

Where the frame time goes, what has been done about it, what was tried and dropped, and what is next. Written to be picked up by whoever continues: a person or a coding agent. Keep the [status](#status) table current.

The target device is a **Moto g84 5G** (Snapdragon 695: two Cortex-A78 at 2.2 GHz and six Cortex-A55; Adreno 619; Android 15), the slowest machine the port is expected to run well on. On an Apple M4 the game has run at full speed with frames to spare all along; the Mac is where correctness is checked, the phone is where speed is measured.

The framework changes live in PortableKit (`portablekit/`, the fork's `sparta` branch, offered upstream in [TeamGDB/PortableKit#44](https://github.com/TeamGDB/PortableKit/pull/44)). This repository only takes them.

## Status

| # | Work | State | Effect measured on the phone |
| --- | --- | --- | --- |
| — | Draw batching in the GE (PortableKit `9a3d053`) | **Done, released in 0.1.4** | Boat fight at ×2, frame skip off: 90–91% → **~100%** speed |
| — | Render thread (`render-thread` branch) | **Parked** — correct but no gain | 90% → 76–92% |
| 1 | Recompiler: dispatcher entries only where needed (`--sparse-entries`) | **Done, released in 0.1.5** | Cycles in game code −6.5% |
| 1b | Recompiler: return hints (`--return-hints`), memory view in a local | **Done, released in 0.1.5** | A further −3.2%: −9.6% in all against 0.1.4 |
| 2 | Fewer render target copies on the GPU | To do | Needed for ×3 on the phone |
| 3 | Cache of static vertices | **CPU-side cache tried in Olympus: does not pay** (see [item 3](#3-cache-of-static-vertices)); a GPU-resident one is still open | — |
| 4 | Recompiler: guest registers in locals | **Closed: no gain on the console even with 4b** (see item 4b) (see [item 4](#4-guest-registers-in-locals-experiment-done)) | Static: more instructions and spills, not fewer |
| 4b | Guest memory accesses without a call in them | **Done for Linux** (PortableKit `PSPRECOMP_AOT_MEMORY_WINDOW`, on in the PortMaster build) | TrimUI Smart Pro fight: game thread 40.3 → 33.6 ms a frame (−17%); x86-64: 3.06 → 2.47 ms |
| 4c | Recompiler: function copies (`--function-copies`) | **Done** (see [Function copies](#function-copies-done-2026-12-10)) | Smart Pro fight: game thread ~37.6 → ~33.8 ms a frame |
| 5 | Small per-draw costs in the renderer | **Partly done** (PortableKit `73a6d93`: list reads, triangle indices); **Sparta not rebuilt with it yet** | Measured in Olympus: ~0.6 ms a frame |

## TrimUI Smart Pro: where it stands (2026-12-10, evening)

**State.** First fight at 1800 MHz: ~34 fps unlimited; with "Limit to 30" a steady 30. Drops to ~22 fps in long sessions are heat: the A133P throttles to 1.0–1.4 GHz at ~80 °C, and at 1.2 GHz the game's code alone takes ~37 ms a frame. No pipeline stutter on a fresh install. Snapshot of this state: tag `smartpro-2026-12-10` in both repositories; `Sparta.snapshot-2026-12-10` on the console.

**Where a frame goes** (~29 ms, fight, 1800 MHz). Game thread 88% busy: ~25 ms of recompiled game code, 3.5–5 ms waiting for the display-list thread. List thread 95% busy (GE commands 25%, vertex decode and skinning 18%, `submit_draw` 11%, framebuffer snapshot 4–6%, texture keys 4%), so a game-thread gain alone turns into waiting on it. Render thread 85% (Vulkan recording; the direct-display copy ~4 ms). The game's code is flat: the hottest function is 2.9%.

**Done today.**
- Direct display (`SPARTA_DIRECT_DISPLAY=1`, PortableKit cc6df02): the Allwinner display engine shows and scales the game's layer, with no Vulkan present. +1.7 fps at the same clock. On in the console's shortcut; not in the PortMaster package (other Allwinner devices untested).
- Shipped pipelines (PortableKit 80a42c4): `pipeline_keys.bin` and the GE8300's `pipeline_cache.bin` beside the binary. Fresh install, first fight: 66 pipelines compiled in play (5.4 s of stalls) → none.
- "Limit to 30 fps" holds 30; vsync off no longer freezes (still has no effect: [MISSING.md](MISSING.md)).
- The late-game freeze: a PowerVR kernel-memory leak through GPU timestamps; timestamps off on that driver.
- CPU clock and temperature in the perf log and overlay; `SPARTA_TRACE_STALLS` frames over 80 ms in the console's play log.

**Tried and does not work (or not measurable).**
- Guest registers in host registers (item 4): three times, no gain; the compiler already keeps a block's values in registers.
- Large pages for guest memory: the 4.9 kernel has none.
- A fresh PGO profile: the current one postdates the last regeneration.
- Prefetching in the framebuffer snapshot and texture keys (PortableKit 5a433bd): the snapshot's share of the list thread fell 6.2% → 3.9%, but fps did not move (three alternating pairs: 33.6 without, 33.8 with). Earlier three pairs had it 0.4 fps slower. Neutral.
- Faster direct-display copy: tiling the quarter turn saves 0.3 ms in a test, nothing in the game; reading the GPU's read-back memory is the cost, on the render thread, which does not limit fps.
- Sound mixing off the game thread (~1 ms): not done; the game reads the mixer's state between calls, so it would need a join on every call.
- Toning down effects: helps the GPU and list thread, not the game's code, which is the limit; not done (it changes the picture).

**What is left.** 1–3% items only: NEON skinning on the list thread, cheaper indirect-call dispatch, sound mixing off the game thread. Heat, not code, decides the long-session frame rate; "Limit to 30" runs cooler.

## Start here (state on 2026-10-15)

**Olympus (Chains of Olympus, same engine and framework) carried this work on 2026-10-15**; its [docs/PERFORMANCE.md](https://github.com/arnaldolima1/gow-chains-of-olympus-pc/blob/main/docs/PERFORMANCE.md) has the details and the phone profiles. For Sparta:

- **PortableKit `73a6d93`** (on the fork's `sparta` branch): display lists read through a host window instead of `GuestMemory::contains` + `load32` per command word (`<prefix>_NO_LIST_WINDOW` turns it off), and triangle indices written in place with the batch's base added (`append_triangle_indices`). On the phone in Olympus: list reads 0.83 → 0.17 Gcycles in 15 s, index building 1.39 → 0.85. **Sparta's submodule is not moved to it yet:** move it, build, check captures on the Mac and the boat bench on the phone.
- **Tried in Olympus and dropped:** a CPU-side cache of decoded vertices for unskinned draws (PortableKit branch `decode-cache-experiment`; exact, 63% hits, but saves about what it costs: the expensive decode is skinning), and GPU vertex decode (`<prefix>_GPU_DECODE=1`: 76–83% speed, the GPU at ~17 ms, as here before).
- **Recommended next, for both games:** item 4's `cold` variant measured at run time on the phone (Olympus's item 1), then NEON skinning (`decode_run<3,1,3>` is about twice the unskinned decode).

### Earlier (2026-10-14, evening)

- **Released: 0.1.5** (macOS and Android), with draw batching (0.1.4) and items 1 and 1b. Sparta `main` and the PortableKit fork's `sparta` branch have everything; PR #44 to TeamGDB carries the PortableKit side (its description predates items 1 and 1b).
- **On the phone at ×2, frame skip off,** the boat fight holds 99–100% speed; the game thread is about half recompiled game code (~8 ms) and half display lists (~6–7 ms). At ×3 the GPU is the limit.
- **Item 4's first experiment is done, and item 4 as planned does not pay** (details in [item 4](#4-guest-registers-in-locals-experiment-done)): with guest registers in locals the compiler spills them to the stack instead of reloading them from `AllegrexContext`, because every guest load and store has a call on its slow path. `AllegrexContext` is, in effect, already the spill area. What would let item 4 pay is item 4b: guest memory accesses with no call in them.
- **Next, to choose:** item 4b (large, framework-wide; measure on the phone before anything else) or item 2 (fewer GPU target copies), which is what ×3 on the phone needs and does nothing for ×2.
- **Windows:** built with clang-cl and released in 0.1.6 ([WINDOWS.md](WINDOWS.md)). On a Radeon RX 7600 the boat fight runs at 60 fps with `guest` about 3 ms a frame, so game code is no limit there. Open: the AMD Vulkan driver (`amdvlk64.dll`) sometimes crashes as the program exits, after the game has stopped.
- The owner runs the long builds (regenerating and compiling the corpus, release builds) unless they say otherwise; short tool builds and test runs are fine to run.

## How to measure

Always measure the same stretch of play, and measure before changing anything.

**On the phone** (`scripts/bench_android.sh`): plays the boat's first fight through scripted input and prints one `[perf]` line a second with averages.

```bash
# A debuggable build, signed with the release key so it installs over the player's app.
set -a; source ../work/keys/release.env; set +a
DEBUGGABLE=1 scripts/build_android.sh
adb install -r build/android/dist/Sparta-android-arm64.apk
adb shell setprop security.perf_harden 0              # once per boot, for simpleperf

scripts/bench_android.sh base SPARTA_HALF_RATE=0                   # numbers only
scripts/bench_android.sh base profile SPARTA_HALF_RATE=0           # plus 15 s of simpleperf
tools/perf/profile_report.py cycles   build/bench/base.data
tools/perf/profile_report.py children build/bench/base.data "VulkanRenderer::submit("
tools/perf/profile_report.py lines    build/bench/base.data "VulkanRenderer::submit("
```

- The app id is `io.sparta`. The game must already be set up in the debuggable app; a release build (not debuggable) cannot be driven this way.
- The script sets `SPARTA_FRAME_SKIP=0` so slowness shows as speed below 100% instead of skipped frames. It never edits `settings.ini`: the phone's owner keeps their own settings (at the time of writing ×2 and *Limit to 30 fps* on), so pass what is measured as variables (`SPARTA_HALF_RATE=0`, `SPARTA_INTERNAL_SCALE=2` or `3`).
- On the `[perf]` line, `guest` is the game thread outside display lists (recompiled code, HLE, kernel), `render` the game thread inside display lists (GE commands, vertex decoding, the renderer), `wait` time the game thread waits (for the GPU, or ahead of real time), `gpu` GPU time a frame.
- **Runs differ.** The guest clock starts from the wall clock, so the fight is not the same twice. Compare averages of several runs, and compare CPU work in **absolute cycles** (`profile_report.py cycles`), never in percentages, which move whenever anything else does.
- Long series of runs heat the phone. `adb shell dumpsys thermalservice` shows the thermal status; 0 is not throttled.

**On the Mac**, for correctness: `scripts/run.sh` with `SPARTA_NO_LAUNCHER=1`, `SPARTA_INPUT_SCRIPT` (key presses at frame numbers: Space through the menus at 620, 920, 1220, 1520, Return at 1900 skips the intro, the fight starts around 3000), `SPARTA_SCREENSHOT_DIR` and `shot NAME` steps, and `SPARTA_FRAME_RATE=30` to turn frame interpolation off. Compare captures of a change against the same run with the change switched off; every new behaviour has a variable that turns it off.

## Where the time goes

The boat's heaviest fight, ×2, frame skip off, with draw batching (0.1.4). The game thread is the limit; it has to fit in 16.7 ms:

| Part of the game thread | ms a frame | Share |
| --- | --- | --- |
| Recompiled game code (and HLE calls from it) | ~8–9 | ~54% |
| Display lists: GE commands, vertex decoding, the renderer | ~6 | ~39% |
| Presents and the rest | ~1 | |
| **GPU**, at ×2 / ×3 | ~11 / 17–19 | separate |

So at ×2 the game now holds full speed with 1–5 ms to spare; at ×3 the GPU is the limit (87% speed measured with 0.1.4).

### The game's draws

- The game makes about **6600 GE prims a frame** of about **9 vertices each** (60–85 thousand vertices a frame). Before draw batching each prim paid the renderer's whole per-draw work: framebuffer texture lookup, alias lookup, texture lookup, pipeline lookup, render area, indices, state. Batching hands about 790 draws a frame to the renderer.
- **42–76% of the vertices** of a frame are byte-identical to the previous frame's (level geometry). The rest are skinned characters, skinned on the CPU while decoding. Measured with a temporary trace hashing each draw's decoded vertices; see item 3.
- What is left of the renderer's per-draw cost, by `profile_report.py children ... "VulkanRenderer::submit("` on 0.1.4: own code ~3.8% of the game thread (vertex conversion into the mapped buffer, uniforms), `triangle_indices` 1.5%, `texture_descriptor` 1.2%, `flush_group` 1.0%, `snapshot_guest_words` 1.0%, `framebuffer_descriptor` 0.9%, `begin_frame` 0.8%.

### The recompiled code

*As it was up to 0.1.4; items 1 and 1b changed it.* `psp_recomp` (`portablekit/tools/codegen_main.cpp`) cuts the executable into 16 KiB units, each one C++ function. **Every instruction word is a dispatcher entry**: the unit's `switch` has a case for each of its 4096 words, and the code is emitted as one block per entry, so every instruction is its own basic block ending in a `goto` to the next. The comment in `generate_auto()` gives the reason: static analysis cannot resolve every computed jump, and an address with no code would stop the runtime.

The effect, read off `clang -S` of a hot unit (`generated_unit_0003.cpp`) for arm64 at `-O2`:

- **~12.6 arm64 instructions and ~4.9 loads per PSP instruction**. Every PSP instruction loads its operands from `AllegrexContext` and stores the result back, because no value can stay in a register across a label every dispatch can reach.
- Keeping only one case in sixteen (an experiment, not a valid program) gave **−26% instructions and −35% loads** for the same unit.
- `__restrict` on the context changed nothing: the labels, not aliasing, are what stop the optimizer.

## Done

**Draw batching in the GE** (PortableKit `9a3d053`, Sparta 0.1.4). `GeState` keeps prims drawn in a row with nothing changed between them (a `state_serial_` that moves with every command except the vertex and index pointers, `BASE`, `OFFSET_ADDR` and the bone matrices, which decoding applies) and sends them as one draw: triangles, strips and fans as one indexed triangle list in the order the renderer expands them in, unindexed sprites appended. The batch is flushed before a block transfer, a patch, at `END`, at the stall address and at the end of a list. Raw draws (`SPARTA_GPU_DECODE=1`) are not batched. `SPARTA_NO_DRAW_BATCH=1` turns it off. Captures on the Mac (title, movie, boat, fight, the Power Up screen, an engine cutscene) match.

Earlier, still relevant: frame skipping (`video.frame_skip`), *Limit to 30 fps* (`video.half_rate`), render areas, partial target copies, depthless passes, no per-frame write-back for this game (`GameProfile::frame_writeback = false`). See the PortableKit history and PR #44.

## Tried and parked: a render thread

Branch `render-thread` in the PortableKit fork (`520f452`, `261a6c1`). Off by default (`<prefix>_RENDER_THREAD=1`). It is correct on the Mac and the phone (title, movie, menus, fight, texture packs, the write-back) but **does not make the game faster on the phone**:

- `submit()` was split in two: the half that reads guest memory (framebuffer texture lookup, the targets' guest words, aliases, a new texture's key and bytes) stays on the game thread; the rest goes to the render thread with the draw, along with presents, movie pictures and the interface's draw lists. Rare calls (settings, captures, packs, the menu) sync with the thread first. Frame interpolation keeps everything on the game thread.
- Handing a draw over means copying its decoded vertices, about 2.5 MB a frame. On this phone that copy cost the game thread about as much as the work it took off it (absolute cycles: decode + submit 11.7 G without the thread, 12.3–12.4 G with it). The phone is memory-bound.
- With GPU vertex decode the copy is smaller, but the GPU (16 ms at ×2) and the render thread (12 ms) become the limit: 92%, no better than without.

Bugs met on the way, kept in that branch and worth knowing:
- Android started the new thread on a slow core (an A55); it now pins itself to the fastest cores (`RENDER_THREAD_ANY_CORE` leaves it to the scheduler).
- The `perf` counters took a mutex at every draw from both threads; they are now atomics there.
- Swapping vertex buffers with `GeState` instead of copying doubled decode time, because the buffers came back too small and grew again.
- The queue had no bound and ran out of memory (`std::bad_alloc`); the game thread now waits at its flip while more than one frame is queued.

Worth another look only once per-draw costs and vertex volume are much smaller, or on a device with more memory bandwidth.

## Next

### 1. Dispatcher entries only where they are needed (done, 0.1.5)

**Idea.** Separate the two roles every word has now:
- **Labels**, where a block starts: every target of a branch or jump inside the unit, and every instruction after a branch's delay slot. These stay `goto` targets, as now.
- **Dispatcher entries**, the `switch` cases a dispatch can land on: function entries, the continuation after every call (`jal`, `jalr`, `bal`, and the import stubs, after which a thread switch may resume), the targets of `j`/`jal` from other units (which use `direct_entry_ids`), the targets of jump tables the analysis resolves, and code addresses referenced from data (function pointers, thread entry points, vtables).

The analysis already computes most of this: `FunctionAnalysis::entry_labels` ("function entry and basic-block/return continuations") and `ProgramAnalysis::covered_entry_labels` (`portablekit/include/psprecomp/program_analysis.hpp`); `generate_auto()` ignores them and uses every word.

**Safety net.** A dispatch to an address that is not an entry leaves the unit through the `switch`'s `default` with `ctx.pc` set; the outer dispatcher finds no function there and runs the **interpreter** from it (`Runtime::run_interpreter_fallback`), which keeps statistics. So a missed entry costs speed, not correctness. A finished port must also run with `PSPRECOMP_NO_INTERPRETER=1` wherever it can.

**What is done** (PortableKit branch `dispatch-entries`, Sparta's `scripts/generate.sh`):
- `psp_recomp --auto … --sparse-entries` (`generate_auto()` in `portablekit/tools/codegen_main.cpp`). Blocks: the analysis' block starts, the targets and fallthroughs of every branch and `j`, and the entries. Entries: every analysis seed (function entries, data and relocated code pointers), the word after every `jal`/`jalr`/`bltzal`-family branch, every `jal` target, branch and `j` targets in another unit, the first word of each unit (straight-line code runs on into it), and every word the analysis never reached (as before). Delay slots are neither.
- A unit entered at an address that has no entry, with no local jump yet, calls the interpreter (new `CorpusHostApi::interpret`, ABI version 2) instead of stopping with "invalid internal function entry". The interpreter stops at the next registered address. A local `jr` to an address without an entry still leaves the unit, and the outer dispatcher comes back to it.
- `scripts/generate.sh` passes `--sparse-entries`; `SPARTA_DENSE_ENTRIES=1 scripts/generate.sh` generates the old way.
- Test `test_automatic_sparse_entries` in `portablekit/tests/test_main.cpp` (`psprecomp_tests` passes).

**Measured so far, without running the game:** 1,040,000 words → 93,774 entries (9%) and about 200,000 blocks (20%). Units 0100 and 0200, compiled with `clang++ -O2` for arm64: 409 → 267 KB and 332 → 205 KB of code (−35 to −38%).

**First run, Mac (M4, dev build, frame skip off):** title, movie and the boat fight look as before, and the log has no `[interpreter]` line: nothing ran without an entry. Guest time in the fight 1.4–2.9 ms a frame; there is no Mac baseline from the old corpus to compare with, so the number that matters is the phone's.

**Phone result** (`scripts/bench_android.sh sparse profile SPARTA_HALF_RATE=0`, against `tooltest`, the draw-batching build, same settings): cycles spent in recompiled code itself 16.47 G → 15.39 G per 15 s (−6.5%, about 0.5 ms a frame); speed 97.7% → 99.3% average; nothing interpreted. Smaller than the code size suggested, because the guest registers still live in `AllegrexContext` (item 4) and because of returns, below.

**Found while measuring: returns.** The hottest spot in the hottest unit (0172, 21% of the game thread) is the unit's `LOCAL_DISPATCH`: every `jr $ra` goes through the PC → entry table and one shared indirect branch, which predicts badly. Next step for this item: at a `jr $ra`, test first the continuations of the same-unit `jal`s to the function it belongs to (`if (jump_target == c) goto L_c;`, a few of them), and only then dispatch through the table. Each return then gets its own well-predicted direct branches.

**Follow-up, done (branches `return-hints`):** the return hints above (`--return-hints`, up to 16 continuations tested per `jr $ra`; 4,599 returns get them), and a second finding from the same profile: every guest load and store reloaded the RAM pointer and limit from the memory view, because the unit received it by reference and guest stores go through a byte pointer that may alias it. Units now copy it into a local (always on). Unit 0172 compiled with the NDK: 2,756 of those reloads → 122, 3% fewer instructions. Measured: Mac run correct (captures, nothing interpreted); phone, same bench, cycles in recompiled code itself 15.39 G → **14.89 G** (−3.2%; −9.6% against the draw-batching build, 16.47 G), guest 8.97 → 8.15 ms a frame, speed 99.6%. One run each, so take the frame times as rough; the cycle counts are the steadier number.

**Android compiler crash.** The NDK r27 clang 18 crashes (segfault in the greedy register allocator) on `generated_unit_0069.cpp` of the sparse corpus; Apple clang and every other unit are fine. `CMakeLists.txt` compiles that one unit with `-mllvm -regalloc=basic` on Android. To check all units after a regeneration, compile each with the NDK clang (3 minutes with 10 jobs); a newer NDK may not need it.

**Steps.**
1. ~~In `generate_auto()`, build the entry set from the analysis (plus data-referenced code addresses and cross-unit jump targets) and the label set from the units' control flow; emit blocks per label and `switch` cases per entry. Keep the old behaviour behind a switch to the generator, to compare.~~ Done, above.
2. Regenerate (`scripts/generate.sh`, about 3 minutes) and rebuild (`scripts/build.sh`, about 15 minutes on an M4; the Android build is longer). These are long builds: the owner runs them.
3. Check: the interpreter statistics in the log after a run through title, movie, boat and fight (how many entries, how many instructions interpreted; anything hot there is a missing entry); captures against the current build; then the phone numbers.
4. Compare `clang -S` instructions per PSP instruction for a few hot units before and after.
5. If it holds: merge `dispatch-entries` into the fork's `sparta` branch, bump the submodule, add it to PR #44 or a new PR (the option is off unless asked for, so other ports are unaffected).

**Reading the interpreter statistics.** The first fallback prints `[interpreter] no recompiled function at …` to the log; `PSPRECOMP_INTERPRETER_VERBOSE=1` prints every new address. When the run loop ends (quitting the game), stderr gets `[interpreter] instructions=… entries=… unique_addresses=…` and the 20 addresses that ran the most (nothing if nothing was interpreted). A hot address there is a missing entry: find which kind of transfer reaches it (`PSPRECOMP_INTERPRETER_WATCH`) and add that kind to the entry rules in `generate_auto()`. With `PSPRECOMP_NO_INTERPRETER=1` a missing entry stops the game with "no entry here and no interpreter", naming the address.

**Risks.** An entry the analysis misses that is hot (a jump table it cannot resolve) runs interpreted: slow, visible in the statistics. Code reached only through a computed jump into the middle of a function. Overlays, if a game loads code later (this one has none). Compile time and memory per unit may change.

### 2. Fewer render target copies (for ×3)

The perf line shows about 34–37 render target copies a frame (`copies`), most for the bloom chain and the shadow maps: a texture read from a target is copied out of it first, because a pass cannot sample its own attachment. Their cost grows with the resolution, which is why ×3 is GPU-bound. Options: sample the target directly when the draw reading it is in another pass (no copy at all), copy only once per target per frame when several draws read the same unchanged area (partly done), merge the shadow maps' extracts.

### 3. Cache of static vertices

**Tried in Olympus, CPU side only (2026-10-15): does not pay.** Decoded vertices of unskinned draws kept with their guest bytes and copied when the bytes are unchanged (PortableKit branch `decode-cache-experiment`). Exact and 63% of lookups hit, but the unskinned decode barely moved and the lookup, compare and copy cost what they saved: the hits are small draws, and most decode time is skinning. Only the GPU-resident form below could pay, and it is a much larger change (batching, frame interpolation and draw replay assume vertices pass through the CPU each frame).

Keep the converted vertices of draws whose source bytes are unchanged (hash of the raw vertex bytes with the vertex type and count) in a persistent GPU buffer, and draw from there instead of decoding, converting and uploading them again. Skinned draws change every frame and stay as they are. PPSSPP has such a cache. Saves decode (~2.9 G cycles in 15 s), part of the conversion and memory bandwidth, which is what this phone is short of.

### 4. Guest registers in locals (experiment done)

**Why.** Generated code reads and writes guest registers as `ctx.gpr[n]`, `ctx.fpr[n]` and the VFPU registers in `AllegrexContext`. Guest memory stores go through a byte pointer (`AotFastView`), and a byte pointer may alias anything, so after every guest store the compiler must assume any `ctx` field changed and reload it. That is the same aliasing that made every access reload the memory view (fixed in 1b by copying the view into a local). Values in locals whose address never escapes cannot be aliased, so the compiler can keep them in host registers.

**Plan, smallest step first:**
1. **Experiment (an hour, no long build).** Take two hot units (0172 and 0180 are the hottest on the phone; 0009, 0010 next) and compare `clang++ -O2` arm64 output (instructions and loads per PSP instruction, see [the recompiled code](#the-recompiled-code)) for: (a) as generated; (b) the RAM pointer as a `std::uint8_t *__restrict` local, which tells the compiler guest stores do not touch `ctx`; (c) by hand, one hot function's registers in locals. If (b) gets most of (c), item 4 is small: `__restrict` was tried before item 1 and did nothing, but then every instruction was a dispatcher entry, which hid any effect.
2. **Per-block locals.** Within each block (from one label to the next goto or exit), load each guest register used into a local on first use, keep it there, and store the ones written back before the block ends and before anything that can observe `ctx`: imports, `rt.` calls, chained calls, the interpreter, `unsupported`, every `return`. The compiler then keeps them in registers across the block without any analysis of its own. Nothing crosses a label, so correctness does not depend on the dispatcher.
3. **Across blocks**, only if 2 pays: liveness per function, so values stay in registers along gotos. This is where the old cache ran MSVC out of memory.

**Check at each step:** compile time and peak memory of the heaviest units with the NDK clang, Apple clang and (on Windows) clang-cl, before any long build; `psprecomp_tests`; captures on the Mac; the phone bench in absolute cycles. Keep it behind a generator option, like `--sparse-entries`, until it has run on every platform.

**The experiment (2026-10-14, on Windows).** `tools/perf/register_locals.py` rewrites a generated unit two ways: `unit`, all 32 GPRs as locals of the whole function, stored back around every `rt.` call and `return`; `blocks`, step 2 above, per-block locals. A third variant, `cold`, leaves the generated code alone and moves the slow paths of `AotFastView` (`slow_->load32(...)` and the like) out of line into `[[gnu::noinline, gnu::cold, clang::preserve_most]]` helpers, so a call on the slow path no longer clobbers the caller's registers. Variant (b) of the plan, a `__restrict` RAM pointer, was not built: it cannot help while the slow path is a call, which may touch `ctx` whatever the pointer's aliasing says. Units 0172 and 0180, compiled with clang-cl 19 at `/O2` for x86-64 and, with `--target=aarch64-pc-windows-msvc`, for arm64; counts of the `_entry` function, change against the unit as generated:

| Variant | x86-64 0172 | x86-64 0180 | arm64 0172 | arm64 0180 |
| --- | --- | --- | --- | --- |
| As generated: instructions · stack loads/stores | 40 771 · 10 209 | 45 374 · 9 593 | 41 514 · 5 207 | 45 424 · 4 246 |
| `unit` | **+35%** · +84% | **+58%** · +163% | **+62%** · +225% | **+85%** · +394% |
| `blocks` | −3% · −3% | +0.3% · +36% | +5% · +63% | +6% · +93% |
| `cold` | −5% · −25% | −2% · +3% | −6% · −9% | +2% · +10% |

Other loads (from `ctx` and guest memory) fall with `blocks` (arm64: −22% and −14%) and `cold` (−16%, −7%), but the stack takes them back. Compile time and memory: `blocks` and `cold` as generated (3–5 s, about 210 MB a unit with clang-cl); `unit` 4–5 times the time.

**Why.** A unit has about 2000 calls, nearly all of them the slow paths of guest loads and stores, inlined at every access. A value that must survive a call needs a callee-saved register or a stack slot; with 32 guest registers live, there are not enough of the first (8 on Win64 x86-64, 10 on arm64), so locals end up on the stack, which is no cheaper than `ctx`. As generated, the compiler simply reloads from `ctx` after a call, and `ctx` acts as the spill area. On x86-64 the same pressure shows in the code as generated: the view's fields (`ram_data_`, `owner_`, `slow_`, the write-watch flag) are spilled and reloaded about 1400 times each in unit 0172, which is what `cold` recovers part of.

**What it means.** Item 4 needs guest memory accesses with no call in them first (item 4b): for example the PSP's address space reserved as one block of host memory, with what the fast path does not cover (EDRAM, unmapped addresses, write-watched pages) caught by page protection and a fault handler instead of a compare and a call, as PPSSPP and Dolphin do. That is a framework-wide change with its own risks (fault handling on every platform, Android included). The static counts here cannot say what it would gain at run time; measure the phone first (`scripts/bench_android.sh`, cycles in recompiled code), since Windows has time to spare. `cold` alone is a small, safe change worth a run-time measurement on the phone; on Windows its effect would be lost in the run-to-run spread (`guest` 2.91 and 3.12 ms in two runs of the same build).

### 4b. Guest memory accesses without a call in them (done for Linux, 2026-12-09)

PortableKit's `PSPRECOMP_AOT_MEMORY_WINDOW` (CMake option, Linux and Android only) keeps guest memory in one host reservation laid out like the PSP's address space: RAM at 0x08000000, EDRAM at 0x04000000 mapped four times from one shared file (so its mirrors, and accesses that cross a mirror's end, behave as on the PSP), the scratchpad at 0x00010000, everything else inaccessible. A generated load or store is the address with its cache bits masked, added to the window's base: no compare, no call. An address with no memory behind it faults instead of throwing "outside PSP RAM", which only a broken access does.

- `scripts/build_portmaster.sh` builds with it on (`MEMORY_WINDOW=OFF` turns it off); `MEMORY_WINDOW=1 scripts/profile_x86.sh build` builds `build/portmaster/x86-window`.
- Checked on x86-64: the same scripted run with and without it, 15 captures and 183 s of mixed audio byte-identical; PortableKit's 21 tests pass both ways.
- On the console its PGO profile must be recorded again (`--pgo-generate`, the fight, `llvm-profdata-19 merge`): with the old profile 277 functions mismatched and the game thread gained only 4%. With a new one (`build/portmaster/pgo/sparta-win.profdata`), 40.3 → 33.6 ms; back to back on a warm console 41.1 → 34.8 ms, 22.0 → 22.6 fps. GPU time rose by 3 ms a frame in both runs with it (shared memory bus, presumably), and the GPU now limits the fight.
- Item 4 (guest registers in locals) can now be measured again: with call-free accesses, `register_locals.py blocks` on unit 0003 for arm64 gave 19 968 instructions and 181 stack loads/stores, against 21 564 and 588 without locals.
- **Item 4 measured again on top of it (2026-12-10): no gain.** `register_locals.py blocks` applied to all 254 units (blocks that call `ctx.execute_signed_add`, which reads and writes `ctx.gpr` itself, left alone), with the window on and a PGO profile recorded for it. On x86-64 the same scripted run gave 18 byte-identical captures and 205 s of byte-identical audio. Statically, arm64: unit 0003 25 505 → 19 968 instructions, 0180 36 523 → 27 252, but 0000 −4% and 0163 +5%. On the TrimUI Smart Pro, alternating runs in the fight: game thread 33.1 and 33.3 ms as built, 32.0 and 33.3 ms with locals, fps unchanged. With the window, the compiler already keeps what a block uses in registers; per-block locals only add loads at block starts. Item 4 is closed.

### Precise image barriers (done, 2026-12-10)

Every image layout transition in the renderer was a barrier from all commands to all commands. PortableKit now gives each one the stages and accesses of its layouts (`<prefix>_FULL_BARRIERS=1` restores the old ones). Synchronization validation on x86-64 reports nothing over 240 s of play and catches a planted missing barrier. On the TrimUI Smart Pro, the same binary alternated: GPU 37.6 / 39.1 → 32.2 / 32.9 ms a frame, fps 22.1 → 23.05 average. The game thread (~34 ms) is the limit again.

### The game thread and the vblank (2026-12-10)

In the first fight on the Smart Pro the game thread works ~34–35 ms a frame, but frames take ~44 ms: the game syncs to the 60 Hz vblank, so a frame that needs slightly more than 33.3 ms waits for the third vblank (20 fps), and the fight runs at a 22–23 fps mix. Game-thread time is therefore the measure to watch; fps will jump once it is reliably under ~33 ms, not before.

Tried on the game thread, 2026-12-10, each with byte-identical captures and audio on x86-64:

- **-O3 for the generated units** (`GENERATED_OPT=3 scripts/build_portmaster.sh`): no better (22.15 vs 22.85 fps alternating). -O2 stays.
- **32 KiB units instead of 16** (psp_recomp's unit span): only 3% of cross-unit calls become in-unit ones; not built.
- **Unit entries in clang's `preserve_none` convention** (PortableKit `PSPRECOMP_AOT_PRESERVE_NONE`, on in the PortMaster build; needs code generated after PortableKit 80f2ad4): entry prologue 43 → 37 instructions; median game thread 35.25 → 34.65 ms over four alternating pairs, within noise. Kept: identical output, cheaper calls.
- About 18% of the game thread's time in generated code is within the first 0x200 bytes of the units' entry functions: the prologue and the entry switch, paid on every guest call into another unit. Cheaper unit entries (smaller functions per guest function, or per-entry trampolines) are the largest CPU item left.

### Function copies (done, 2026-12-10)

The fix for that entry cost: `psp_recomp --function-copies` (PortableKit; on in `scripts/generate.sh`, `SPARTA_FUNCTION_COPIES=0` leaves it out). A guest function called by a fixed `jal` from another unit also gets a C++ function of its own, made of the blocks it reaches up to its `jr $ra`, with no dispatcher; cross-unit calls go to it, and the unit keeps its own blocks for every other way in. 5,600 of the 7,413 cross-unit callees qualify (at most 256 instructions; no linking branch, no call into its own unit, no `jr` through another register).

Those exclusions keep the run exact. The first version also copied functions that call within their own unit; the copy calls through the runtime where the unit used a goto, every such dispatch counts towards the kernel's starvation boundary (a thread switch), and the game was scheduled differently: captures drifted from frame 600. With them left out, captures and 195 s of audio are byte-identical on x86-64.

Smart Pro, first fight, new PGO profile, three alternating pairs: game thread 35.5 / 37.6 / 39.7 → **34.0 / 33.3 / 34.2 ms**, fps 21.6 → 22.3 average. The source grows from 100 to ~120 MB.

Tried and dropped the same night: copies that also take in the functions they call within their own unit (a goto, as in the unit, with each `jr` counting a local transfer and testing the copy's return points, so still byte-identical on x86-64). 7,136 copies and 86% of cross-unit call traffic instead of 60%, but the code grows to 143 MB and the Smart Pro got slower: game thread 37.7 / 32.7 / 38.0 vs 34.4 / 33.1 / 33.2 ms alternating, with a new PGO profile. Duplicated callees cost more in the instruction cache than the entries save.
Retested on a freshly booted console, same result (32.1 / 33.0 / 32.3 vs 30.4 / 30.9 / 31.1 ms). Smaller copies (at most 64 instructions: 4,706 copies, 56% of the traffic, 111 MB of source) are slower too: 33.3 / 35.3 / 31.8 vs 31.2 / 31.0 / 31.8 ms. 256 instructions stays.

### A freshly booted console is much faster (2026-12-10)

After a reboot in the night (03:26), the same installed build ran the first fight at **28.3–29.2 fps, game thread ~31 ms, GPU ~27 ms**, against 22–23 fps, ~34 ms and ~33 ms in the hours before; it stayed there over 13 runs and 62 °C. So whatever slowed the console before was not heat, and not the build. The likely cause is the test harness itself: the console's Remote Terminal never reaps the shell of a finished command, and the benchmarks polled it every 10 s for about 12 hours (69 zombies 38 minutes after the reboot; about 2,000 lagged the console once before, and the run before this reboot hung it). Not proven: no count was taken before the reboot. A benchmark series now runs on the console in one script (`series.sh` in `sparta-dev`), started with one call and polled once a minute. `meminfo-0400.txt` and `gpustate-0400.txt` there are the fresh-boot state, in case it is something else. **Reboot the console before a series of benchmarks**, and compare builds only within one series.

### Where the fight's time goes now, and fewer copies on the list thread (2026-12-10)

A profile of the fight on the freshly booted Smart Pro (function-copies build): the GE display-list thread is the busiest (~88% of a core), then the game thread (~77%), the render thread (~75%, `PreparedDraw::run` 59%) and the submit thread (~48%, the driver's ioctls). A third of the list thread was libc, most of it `memcpy`'s large-copy loop. Counted on x86-64 with an `LD_PRELOAD` shim that sums `memcpy`/`memmove`/`memset` bytes by caller (the PC does the same work per frame): `fill_draw_state` copied ~2.1 MB a frame (seven state blocks for each of ~950 draws), and opening a batch with `std::swap(batch_, call)` copied a whole 976-byte draw call three times (2.6 MB).

PortableKit 9ba788a: the state is copied only when `state_serial_` has moved, and a batch takes the call by move. `memcpy` from the game's own code 5.5 → 1.9 MB a frame; captures and audio byte-identical; `<prefix>_FULL_DRAW_STATE=1` copies every time. Smart Pro, three alternating pairs (one console-side series): **27.0 / 27.3 / 26.9 → 28.1 / 28.0 / 27.4 fps**, game thread ~32.6 → ~31.6 ms.

Left: `block_transfer` (1.35 MB a frame of guest copies the game asks for), and `vector<uint16_t>::resize` zero-filling indices that are overwritten at once (0.55 MB, 7,700 calls).

### mul.s without its check on AArch64 (2026-12-10)

Every generated `mul.s` checked for infinity times zero, to give the PSP's NaN, 0x7FC00000 (17,914 multiplies). An AArch64 FMUL returns exactly that default NaN itself (checked on the Smart Pro's A53 for all eight signed cases: `fmul` in the scratch test), so PortableKit 898a8f0 emits `PSPRECOMP_MUL_S`, a plain multiply on AArch64 and the old check elsewhere (x86-64 gives 0xFFC00000); `PSPRECOMP_CHECKED_MUL_S` keeps the check everywhere. Each multiply stays one statement, so clang's default `-ffp-contract=on` cannot fuse it. x86-64 output unchanged (byte-identical, as it should be). Smart Pro, two series of three alternating pairs with a new PGO profile (`sparta-mul.profdata`): game thread 31.4 / 31.6 / 36.2 / 33.2 / 32.6 / 32.3 → **30.1 / 33.8 / 31.0 / 30.0 / 30.1 / 30.9 ms**, fps ~27.3 → ~28.3.

### A mirrored memory window (2026-12-10)

With the window, every guest access was `add`, `and 0x1FFFFFFF`, `ldr`. PortableKit bf28ef8 (`PSPRECOMP_AOT_MIRRORED_WINDOW`, on in the PortMaster build; `MIRRORED_WINDOW=OFF scripts/build_portmaster.sh` leaves it out) reserves all 4 GiB of guest addresses and maps the 512 MiB layout eight times over the same memory (RAM is now a memfd like EDRAM), so the mask goes. The Smart Pro's kernel has no transparent huge pages, so a shared mapping costs nothing in TLB reach. x86-64 byte-identical. Smart Pro, four alternating pairs, new PGO profile (`sparta-mir.profdata`): game thread 30.7 / 30.3 / 30.1 / 31.3 → **29.3 / 29.4 / 30.1 / 30.0 ms**.

**State after the night:** first fight ~28 fps, game thread ~29.7 ms, GPU ~29.5 ms, list thread close behind. The GPU and the game thread are now level; the next gains need both.

### Item 4 again: guest word accesses of their own type (2026-12-10)

Item 4's goal (guest registers kept in host registers) without rewriting generated code: PortableKit 0e31ad9 (`PSPRECOMP_AOT_TYPED_GUEST_MEMORY`, on in the PortMaster build; `TYPED_GUEST_MEMORY=OFF scripts/build_portmaster.sh` leaves it out) makes each guest word access an access of an enum type, which strict aliasing keeps apart from `AllegrexContext`. arm64, units 0003 / 0180: instructions −15% / −7%, stack traffic about halved. Byte and halfword accesses must stay byte copies: with types of their own too, the console build crashed entering the fight (a halfword load moved above the word store it reads), while the x86-64 byte check passed. Smart Pro, alternating runs, profile `sparta-tb.profdata`: game thread 28.4 / 28.9 / 29.5 / 28.2 → **26.2 / 26.7 / 27.1 ms** (a fourth run, 29.7, had its GPU time jump too); fps ~28.2 → ~29.1.

### The GPU: what a pass costs on the GE8300 (2026-12-10)

A standalone Vulkan test on the Smart Pro (12 one-draw passes into one 480x272 image): **~0.5 ms a pass, whatever its area (64x64 or 480x272) and whether it loads or stores** (so not memory bandwidth); a pass with no draw is free; a copy between passes adds 0.25–0.5 ms. Twelve draws in one pass: 0.8 ms in all. In the first fight the GPU spends ~13 ms a frame in eleven small effect passes (bloom chains, 1–2 draws each). Thirteen copies a frame: four sample *another* target (two of them full-screen), nine sample the target being drawn (a bloom chain inside one 512-wide buffer).

PortableKit a4f2fc5 samples another target directly instead of copying it (`SPARTA_NO_DIRECT_SAMPLING=1` copies as before): the passes after those four take 0.9–1.0 ms instead of 1.1–1.6 ms. The frame-level series on a hot console (fps 29 → 27 for the same build) stayed within run-to-run spread. Console captures cannot be compared byte for byte (runs are not deterministic there); they look right, and x86-64 is byte-identical.

### Self-sampling without copies: feedback loops (2026-12-10)

PortableKit (feedback loops) draws the bloom chain's self-sampling steps with `VK_EXT_attachment_feedback_loop_layout` instead of copying the target first: the target stays in `ATTACHMENT_FEEDBACK_LOOP_OPTIMAL`, its passes use loop variants of the render passes and pipelines with the feedback-loop flag, and a barrier replaces each copy. Only targets without depth (the main pass keeps its pipelines). `SPARTA_NO_FEEDBACK_LOOPS=1` copies as before. The Smart Pro's loader does not export Vulkan 1.1 functions itself: `vkGetPhysicalDeviceFeatures2` has to come from `vkGetInstanceProcAddr`, or the binary does not start.

First fight, 4 + 4 alternating 60 s runs on a hot console (~69 °C): **GPU 31.6 → 30.0 ms**, every loop run below every copy run; fps 25.2 → 25.7 (heat-limited). Less than the microbenchmark's 0.44 ms a copy: the steps still end their pass for the barrier.

Picture: x86-64 (lavapipe) differs in 15–18 pixels at the left edge by 1/255. The chain reads a 1-pixel filter margin that overlaps the area the same draw writes (read 256×256 at 0,0 while drawing at 256,0); a copy gives the old texel, a loop whichever the GPU wrote first. On a PSP that column is outside the texture and never read, so both are equally inexact there. No draw reads the area it writes.

Feedback loops on targets with depth too (the shadow target 0x04161800 samples itself twice a frame; the main scene never does): 3 + 3 alternating runs, GPU 27.2 → 26.2 ms; x86-64 captures byte-identical to the depthless-only build. Four 64×64 extracts and one other copy remain per fight frame.

**Barriers.** A traced fight frame had 31 `vkCmdPipelineBarrier` calls; the vkpass test puts each at ~0.17 ms of drained GPU on the GE8300 whatever it covers (four 64×64 copies with a barrier pair each: 2.4 ms; the same with one barrier before and one after: 1.0 ms). Two changes (PortableKit bfca9ea, 6dc91e4): `extract_ahead()` records one batched barrier before a target's extracts and one after (`transition_many()`, off switch `SPARTA_NO_BATCHED_BARRIERS`), and it no longer returns a target to the attachment layout before a draw that samples it directly, which had cost two barriers each time; a target leaving a feedback loop for a direct sample takes one barrier, not two. 3 + 3 alternating runs each: GPU 25.7 → 24.9 ms, then → 23.8 ms, fps 28.7 → 29.8. x86-64 captures byte-identical; no synchronization-validation messages through the fight.

**The present.** Each frame the present cleared the 1280×720 swapchain image, blitted the 480×272 frame into it, then loaded and stored the whole image again in the interface's render pass for the opaque-alpha pass (the display plane blends by per-pixel alpha), with six barriers, nine with the perf overlay. Now one render pass (the interface's, cleared instead of loaded) draws the frame through a sampler, the overlay, the alpha pass and ImGui: two barriers, one store of the image (PortableKit c5c82a9; `SPARTA_BLIT_PRESENT=1` restores the blits). 3 + 3 alternating runs: 29.5 → 31.3 fps, game thread 26.8 → 25.3 ms; the GPU timer excludes the present, so it did not move. The game thread gained from the freed memory bus. x86-64 window captures byte-identical outside the overlay and ImGui's fading hint.

**Not possible: the chain in one pass.** With a subpass self-dependency and a barrier between draws, twelve sampling draws in one pass take 1.0 ms instead of 7.1 ms, but the GE8300 driver does not honour the barrier: a test chain (each 64-pixel band reads the band to its left) is right only where tiles happen to be drawn in order, and wrong in the last tile row (it reads the cleared image). Each step has to stay its own pass.

**What the GPU's frame is made of** (measurement builds, not committed; first fight, pass timing on, warm console): normal 35–37 ms; every draw's scissor cut to one pixel (no pixel work) ~30 ms; every draw cut to its first triangle (almost no vertex or pixel work) ~30 ms. So vertices and pixels together are only ~6 ms: about 30 ms a frame does not depend on what is drawn. A fight frame has 17 passes (three on 0x04161800, the main target split in three by the effects that sample it, nine bloom steps, the present). Single-draw passes of a few vertices take 0.8–4.4 ms in the trace, far over the microbenchmark's 0.5 ms, and why is not known yet. The GPU clock is fixed at 700 MHz (`/sys/kernel/debug/sunxi_gpu/dump`: dvfs off), and its power-down (APM) does not happen during the fight (4 events in a 60 s run, all before it).

**Why a small pass costs more in the game: memory contention.** The pass microbenchmark beside a CPU memory copier on the Smart Pro: idle or one copying thread (2.1 GB/s), 12 passes take 6.1 ms; three copying threads (3.3 GB/s in all, the bus saturated), 12.6 ms, and 21.6 ms with copies between. In the fight the game leaves a one-thread copier 0.9–1.0 GB/s instead of 2.1, and with the copier running the game thread goes from ~28 to 38–46 ms a frame: CPU and GPU are both memory-bound. DRAM runs at its stock 1584 MT/s on 32 bits (no frequency scaling), and the 4.9 kernel has no huge pages (`CONFIG_TRANSPARENT_HUGEPAGE` and `CONFIG_HUGETLBFS` off) and no perf events.

**Heat.** Sustained fighting holds the CPU at 78–81 °C; above the first trip point (70 °C) the kernel steps the CPU down to 1.6 GHz, sometimes 1.4 GHz, within ~30 s. A freshly booted, cool console fights at a steady ~30 fps (29.3–29.4 average over 30 s); a hot one at 25–27. Less CPU and memory work also means less throttling.

**Threads in the fight** (PortableKit 3a691fe names them; % of one core): game code (main) 92, `pk-lists` 93, `pk-render` 74, `pk-submit` 39 (34 of it in the driver), audio 18. Profile (`tools/perf/sampler.c`): `pk-render` is 52% `VulkanRenderer::draw`, 17% the driver; `pk-lists` is 23% `GeState::execute`, 17% vertex decoding, 12% `submit_draw`, 8% `snapshot_guest_words`, 11% `memcpy`'s bulk loop (called from the draw hand-off, `submit_draw` and `GeState::execute`).

**Next:** the list and render threads (more CPU than the game itself, and memory traffic that slows the GPU): a build with line information, then the hot lines of `VulkanRenderer::draw` and `GeState::execute`.

### 5. Small per-draw costs

From the profiles, each worth a few tenths of a millisecond:
- ~~`triangle_indices`~~: done differently in PortableKit `73a6d93`, written in place with the base added (and display list words read through a host window). Measured in Olympus.
- `find_framebuffer_texture`: the targets are all in VRAM; a texture in main RAM can be rejected before looking at any target.
- `multiply(view, world)` for every draw: compute it when either matrix changes.
- `texture_descriptor`: the per-list memo is a `std::map` keyed by seven fields.

## Lessons

- **Measure, then change.** Profiles found every real cause here; the plausible guesses (a render thread) did not pay.
- **Absolute cycles, not percentages,** when comparing builds.
- On a phone, **memory traffic** is the cost to watch: copying data to hand it over can cost what moving the work saves.
- Android's scheduler may put a new busy thread on a slow core.
- An unbounded queue between threads will eventually run out of memory.
- `adb` drops when the phone sleeps or the cable moves; scripts must notice a dead app instead of waiting for a log line forever (`bench_android.sh` does).
