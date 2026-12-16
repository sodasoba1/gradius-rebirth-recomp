# Gradius ReBirth (WGGE v257 "Updated", WiiWare NTSC-U) - native recomp notes

Same pipeline/runtime as Contra and Castlevania ReBirth (same M2 engine, same RVL SDK Feb 2009 core).

## Status (first session)
- Linux headless: health screen, save creation (bak000, bak001, banner.bin), title, meter select,
  full story intro, launch sequence, Stage 1 gameplay. No runtime code changes needed.
- Windows exe built, not yet run on Windows. Audio not verified. Online Ranking untested
  (links DWC/NHTTP/SSL/SOCKET/NCD/NWC24; no network emulation). Also links USB KBD/HID (/dev/usb/hid opened).

## Source title
- WAD sha1 88cd16f68c0a55fa0be05fbd098e974c757e8e84. Title 00010001-57474445 (WGGE), title version 257,
  IOS55, group A4, 7 contents, boot index 6.
- Contents: 0 banner/meta, 1 main DOL LZ11 (2,975,552 bytes, sha1 ce8939570323401023f44f172e74fd8346d55e84),
  2 U8 data, 3/4/5 U8 (type 0x8001), 6 loader DOL.

## Binary
- Entry 0x80004050, .text 0x80006F20-0x80230308, dtk: 6,939 functions. Unlike Contra/Castlevania the SDK
  sits low (~0x800C0000-0x80148000) with homebutton from 0x80148150; recomp traces every named function.
- Naming: xmatch vs Castlevania (3,303), Contra (2,962), Chocobo (1,814; it shares the DWC/NHTTP libs),
  then size-sequence refs (681). Manual: KPADInit 0x8010F0D0, KPADRead 0x8010E990 (this build calls
  KPADRead, not KPADReadEx - hle.txt has both).

## game.h constants
- __AXDSPResumeCallback 0x800EE110, DecrementerExceptionCallback 0x800C6B50, iosFree 0x800FBD80,
  OSExitThread 0x800CF190, SelectThread idle loop 0x800CEE28, interrupt table r13-0x5B20, IOS heap r13-0x6DC4.

## Testing notes
- Menus confirm with 2 (sideways remote). AUTOPRESS example used:
  2 every 150 VI from 600 to 3000, then 1 held in bursts (shoot).

## Build
    python3 tools/prepare_wad.py Gradius_Rebirth_Updated_NTSC-U.wad game
    cd src && python3 recomp.py ../game/main.dol symbols.txt gen 300
    cmake -S . -B build-nx -G Ninja -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake && ninja -C build-nx   (Switch .nro)
    (The upstream Linux headless / Windows builds were removed in this fork.)

## Follow-up optimisation investigation: Castlevania recompiler techniques

**Status: investigation only. Do not treat this section as approval to change the recompiler.** Gradius already has a working Switch port and documented headless gameplay through Stage 1. Preserve the current working behaviour. No optimisation is worth a regression in gameplay or stability.

### Candidate changes

The Switch Castlevania ReBirth recompiler has two additional techniques not present as complete features in this Gradius `src/recomp.py` snapshot:

1. **Non-leaf register caching** (`RECOMP_NONLEAF`, `RECOMP_NONLEAF_CHECK`): keeps frequently used callee-saved GPR/FPR values in generated C++ locals across calls, based on the PPC EABI callee-save contract. Castlevania currently caches a bounded set (8 GPRs and 6 FPRs) and synchronises them back to `Ctx` at required boundaries.
   - Perceived benefit: fewer repeated context loads/stores in non-leaf functions; potentially lower generated instruction count and memory traffic. No Gradius-specific speedup has yet been established.
   - Main risk: stale guest register state across direct/indirect calls, callbacks, interrupts, exceptions, or unusual return paths. This is a correctness-sensitive transformation, not a simple code-generation tweak.

2. **GX FIFO write inlining**: Castlevania recognises a specific GX FIFO store form (base plus `-0x8000`) and emits direct ring-buffer writes for matched sites, falling back to the generic path otherwise.
   - Perceived benefit: lower dispatch overhead for hot GX FIFO writes.
   - Main risk: wrong address classification or altered FIFO ordering, wrap/full handling, synchronisation, or runtime side effects. Gradius is GX-heavy, but that alone does not prove that this exact fast path is applicable or safe.

Reference implementation: `sodasoba1/castlevania-rebirth-recomp-switch`, especially `src/recomp.py` and the associated GX runtime. Port selectively. Do not replace Gradius's recompiler with Castlevania's. Existing CR liveness (`crlive.py`), compare/branch fusion, leaf locals, stack fast paths and save/restore helper inlining are already present in Gradius and should be preserved.

### Required implementation sequence and gates

1. Capture the current working baseline first: commit SHA, DOL/symbol input hashes, generated-code statistics, reproducible generation command, successful NRO build and gameplay test notes. Preserve baseline generated output for diffing.
2. Inspect Gradius-specific call/return patterns, indirect dispatch, callbacks, interrupts/exceptions, PPC ABI use, paired-single state, and GX FIFO access patterns. The Gradius SDK and game address layout differ from Contra and Castlevania; do not copy their addresses, idle-loop assumptions, HLE mappings or game-specific configuration.
3. Implement one optimisation at a time, behind a switch with the existing code path available. Keep the optimisation disabled by default until all correctness and gameplay gates pass.
4. For non-leaf caching, use a checker equivalent to Castlevania's `RECOMP_NONLEAF_CHECK=1`. Test direct/indirect/nested calls, callbacks, interrupt and exception entry/exit, tail exits, and all cached GPR/FPR/paired-single register paths. Investigate every mismatch; no unexplained mismatch is acceptable.
5. For GX FIFO inlining, first inventory actual Gradius generated stores that match the exact FIFO address form. Instrument every match. Verify write width/value/order, ring-buffer wrap and capacity, flush/synchronisation, and equivalence with the generic runtime path. If the exact pattern or semantics differ, do not port the optimisation.
6. Regenerate from identical DOL and symbol inputs. Review the complete generated diff and statistics. Check for unexpected function boundary/table changes, missing register write-backs, altered branch targets, changed idle-loop handling, and new unimplemented instructions.
7. Build both baseline and candidate NROs using the documented Switch toolchain. Keep the build reproducible and avoid triggering unrelated GitHub Actions/workflows for this investigation.
8. A/B test on the same Switch, clocks, settings and save state. At minimum verify boot, health screen, save creation, title/menu navigation, meter selection, story intro, launch sequence, Stage 1 and sustained gameplay; test controls, audio, frame pacing, rendering/EFB copies, GX activity, save persistence, suspend/resume and repeated launches.
9. Expand coverage before enabling by default: complete all stages, bosses, transitions, death/respawn, continues and game-over paths. Also test any Gradius-specific modes and peripheral paths that can be exercised. Online Ranking/network services and USB HID/keyboard paths are already documented as untested; keep those gaps explicit and do not claim they are validated by ordinary gameplay.
10. Measure the same repeatable scenes on hardware. Compare generated instruction/load/store counts, CPU/frame time, frame pacing and GX submission cost. Report both average and worst-case behaviour; code-size or instruction-count reduction alone does not establish a real speedup.

### Acceptance criteria

- No regression in existing Gradius gameplay, rendering, audio, input, timing, saves, transitions or stability.
- Non-leaf checker has no unexplained state mismatches; FIFO output is demonstrably equivalent to the generic path for every matched site.
- Baseline and optimised/fallback builds both compile and run.
- A repeatable Switch measurement demonstrates a meaningful benefit. If the benefit is negligible, inconsistent or unmeasured, leave the optimisation disabled.
- Record exact commit, input hashes, build settings, hardware, test coverage, results and outstanding limitations here. Do not label Stage 1-only coverage as full-game validation.



## Follow-up: Switch hardware profiling and renderer optimisation plan

**Agent task: prepare the measurement infrastructure and targeted experiments before attempting further optimisation.** This is a working port; preserve the current playable build. Do not make speculative performance changes or trade correctness for benchmark numbers.

### Current evidence and working hypothesis

The current `SWITCH.md` records handheld results from `gradius.log`:
- 1x internal resolution: 60 FPS in tested stages, with game-thread CPU load reaching roughly 70% at default clocks.
- 2x/3x: busy scenes can fall to roughly 30–45 FPS while the game CPU is mostly idle and the GX thread waits on the GPU. The notes identify this as fill-rate/GPU-bound behaviour; the handheld GPU's default clock is recorded as 307 MHz.
- GPU boost options already exist. CPU/GPU/RAM boost controls, GL threading, GX overlap and renderer caches are already implemented.

Treat these as historical observations, not a fresh benchmark or proof that every scene has the same bottleneck. First reproduce them on hardware and record the exact build, settings, scene and clock state. The main hypothesis is that higher-resolution slowdown is primarily GPU/fill-rate or render-pass cost, not a shortage of generated PPC CPU code. Verify this with measurements before changing priorities.

### Hardware and platform constraints

Target the original Nintendo Switch (Tegra X1, ARM Cortex-A57 CPU and Maxwell-based NVIDIA GPU), in both handheld and docked modes. Account for different display sizes, power/thermal limits, memory bandwidth and system clock policy. Do not assume desktop OpenGL behaviour or desktop GPU profiling tools are representative of Mesa/Nouveau on Switch.

The existing platform design has important constraints:
- One EGL/GL context is intentional; the Mesa/Nouveau driver previously crashed with two contexts used from separate threads.
- GX rendering/presentation, Mesa GL threading and the emulated VI timing interact. Do not redesign context ownership or frame pacing without a reproducible test.
- Clock controls must continue restoring system settings on exit, focus loss, sleep and dock/handheld transitions.
- Keep debug screenshots/frame logging disabled for performance measurements unless explicitly measuring their overhead.

### Phase 1 — establish a reproducible baseline (do this first)

Prepare a benchmark protocol and machine-readable log output. Do not start by changing rendering or recompiler behaviour.

1. Record the source commit SHA, generated-code input hashes (WAD/DOL and symbols where available), generator environment/command, devkitPro/devkitA64 versions, compiler version, build flags, NRO hash, Switch model/firmware, handheld/docked state and relevant configuration.
2. Identify repeatable gameplay scenes and a repeatable route/input sequence. Include a relatively quiet scene, a busy stage section, a boss/large-effects scene and a transition. Record how each scene is reached and how long it is measured.
3. Run an A/B matrix with identical scene, save state, duration and settings:
   - 1x, 2x and 3x internal resolution at stock clocks.
   - 2x with GPU boost levels compared independently.
   - 2x with CPU boost on/off.
   - 2x with handheld RAM boost on/off (where applicable).
   - GL thread on/off.
   - `gpu_frames_ahead` values including 0, 1 and 2, where safe.
   - Relevant output filters separately; do not mix internal render resolution with final presentation-filter cost.
4. Repeat runs sufficiently to identify variance and thermal drift. Alternate A/B order where practical; allow the device to return to comparable thermal conditions.
5. Store raw logs and a concise CSV/JSON summary under a dedicated benchmark-results directory. Include configuration and build metadata with every result. Do not commit huge raw captures unless they are useful and reasonably sized; document how to reproduce them.

### Phase 2 — profiling instrumentation

Audit the existing perf logging and `watchdog.cpp` before adding another profiler. Reuse existing counters where reliable. Add low-overhead, opt-in instrumentation for:
- Game/guest thread execution time per frame.
- GX FIFO parse time and submitted work.
- CPU time spent building/submitting GL commands.
- Time blocked waiting for GX work, draw-done, fences or swap/presentation.
- GPU execution/wait estimates only where the platform exposes a trustworthy measurement; label inferred wait time as an estimate, not GPU execution time.
- Frame interval and missed/late retraces, plus rolling average, median, 95th/99th percentile and worst frame time.
- Vertex/index counts, draw calls, state changes, texture uploads/cache hits and misses, framebuffer/EFB copy counts, render-target changes and allocation events where measurable.
- CPU/GPU/RAM clock state, handheld/docked state and temperature/throttling indicators if safely accessible.

Instrumentation requirements:
- Must be disabled by default for normal play.
- Avoid per-draw logging and allocations in hot paths; aggregate counters and emit summaries periodically or on exit.
- Use monotonic timing and clearly document units, sampling windows and counter semantics.
- Ensure thread-safe counter collection without introducing locks/contention into the GX hot path. Consider per-thread counters or atomics with measured overhead.
- Measure profiler-on versus profiler-off overhead at 1x and 2x. If material, reduce sampling or make detailed counters separately selectable.
- Keep watchdog stall diagnostics distinct from ordinary frame-time metrics.

### Phase 3 — investigate and prototype in this order

Only proceed once the baseline indicates the relevant subsystem is limiting performance. Make one isolated change per experiment, retain a runtime/config fallback, and compare against the same baseline.

#### A. GPU/rendering pipeline (first optimisation target if GPU-bound)

Inspect the GX-to-OpenGL translation and presentation path for:
- Redundant framebuffer binds, attachment changes, clears, copies and EFB read/write operations.
- Unnecessary texture uploads, texture recreation, format conversion and cache invalidation.
- Paletted texture cache key correctness and cache hit/miss behaviour (image plus palette identity).
- Redundant GL state calls beyond the existing shadow-state cache.
- Vertex/index buffer allocation, mapping, wrap and submission costs.
- Overdraw/fill-rate and intermediate surface sizes at 1x/2x/3x.
- Whether compatible final output effects can be combined into one presentation shader/pass rather than multiple passes.
- Whether scaling can avoid unnecessary intermediate copies/conversions while preserving the game's internal render target and Wii GX semantics.

Do not remove EFB copies, clears, depth operations or texture barriers merely because they look redundant. Validate ordering, visibility, blending, depth, alpha, pixel format and copy semantics against the existing path. Test screenshots and moving gameplay, not just static screens.

#### B. Thread scheduling and synchronisation

Audit `host_thread.cpp/.h`, GX worker, GL thread and audio thread placement. Determine actual core affinity and migration behaviour on Switch before changing it. Measure whether game, GX, Mesa GL and audio work contend on the same Cortex-A57 core.

Experiment with core pinning and scheduling one variable at a time. Optimise frame-time consistency and tail latency, not just average FPS. Verify no priority inversion, starvation, audio underruns, deadlocks or regressions on suspend/resume and dock changes. Do not assume all four cores are freely available to the application.

#### C. Generated AArch64 code and compiler flags

The existing recompiler already has CR liveness, compare/branch fusion, leaf-local register caching, stack-relative fast paths and memory fast paths. Preserve these transformations.

Use the actual devkitA64 compiler/toolchain to compare current `-O2` against carefully selected alternatives such as `-O3` and relevant target/tuning flags. Inspect generated AArch64 assembly and binary size; benchmark on hardware. Larger code or fewer source-level operations is not automatically faster on the A57 due to instruction-cache pressure, register pressure and compiler transformations.

Profile central dispatch, indirect calls, guest memory address calculation and register synchronisation before proposing further recompiler passes. Any new pass must have a correctness checker or differential validation, be independently switchable, and retain the known-good fallback. Do not enable an unproven pass by default.

#### D. Memory and cache behaviour

Measure allocation frequency and peak memory before changing guest memory mapping. Investigate temporary vertex/index allocations, texture cache growth, alignment, cache-line contention between GX FIFO producer/consumer and avoidable copies. Preserve the existing guest address mapping and fault behaviour unless a specific measured issue requires change. Verify ring-buffer wrap/full handling and memory ordering under stress.

#### E. Optional adaptive performance mode (later, not a prerequisite)

Only after trustworthy profiling exists, consider an opt-in controller that distinguishes CPU-bound, GPU-bound and synchronisation-bound frames. Potential controls include GPU clock floor and internal resolution; do not automatically alter clocks/resolution based on noisy single-frame measurements.

Use rolling windows, hysteresis, minimum dwell times and safe thermal/power limits to prevent oscillation. Manual settings must remain available and authoritative. Never claim stable 60 FPS unless measured across representative scenes and sustained runs.

### Required tests and acceptance gates

For every code change:
- Build a baseline and candidate NRO with the same toolchain/configuration. Keep the build reproducible.
- Run host-side/unit tests for new pure logic where possible; add deterministic tests for counters, rolling statistics, hysteresis and benchmark parsing.
- Run Switch hardware A/B tests using the same scenes, input route, save, resolution, filters, clocks and thermal conditions.
- Verify title/menus, gameplay, busy effects, bosses, stage transitions, death/respawn, continues, game-over, audio, input, saves, suspend/resume, repeated launches and clean exit.
- Compare image output for rendering changes (including EFB copies, depth, blending, texture formats and filters); investigate any visual differences.
- Check audio continuity and frame pacing; no new underruns, stutter, deadlocks, crashes or timing drift.
- Run extended sessions to expose memory growth, cache leaks and thermal throttling.
- Report average and percentile frame times, worst cases, FPS, CPU/GX timings, clock state, memory use and profiler overhead. Include raw data or a reproducible way to obtain it.
- A performance claim requires repeatable hardware evidence and no correctness regression. Instruction-count reduction, a successful compile or one short gameplay test is insufficient.

### Agent boundaries and delivery

- Work on the existing active project branch; inspect the current branch/head before committing. Do not create unnecessary branches or rewrite history.
- Initial task is profiling/test infrastructure and a written benchmark protocol. Do not begin broad renderer/recompiler rewrites.
- Do not trigger GitHub Actions/workflow runs merely to explore. Build locally with the documented devkitPro toolchain when available; do not claim a hardware test that was not performed.
- Do not change the original upstream repository. Keep Switch-specific work in this fork.
- Keep changes small and independently reviewable. Before modifying a hot path, explain the measured bottleneck, proposed change, correctness risks and fallback.
- Update `SWITCH.md` with confirmed measurement methodology and actual results only. Keep hypotheses and unverified expectations in this investigation plan.
- At completion, report files changed, commands run, build result, hardware tests actually performed, benchmark comparisons, known gaps and the next evidence-based task.

### Useful existing implementation points

Start by auditing these files rather than assuming the design:
- `src/runtime/gx_fifo.cpp` and related GX FIFO code — producer/consumer and ring-buffer behaviour.
- `src/runtime/hle_gx.cpp` — configurable draw-done overlap and wait accounting.
- `src/runtime/watchdog.cpp` — existing stall diagnostics.
- `src/runtime/gl_platform_switch.cpp` — EGL context, swap, output scaler, clocks/presentation integration.
- `src/runtime/host_thread.cpp/.h` — libnx thread creation and affinity.
- `src/runtime/config.h` and overlay/config parsing — existing performance controls.
- `src/CMakeLists.txt` — Switch-only build flags and NRO target.
- `SWITCH.md` — documented hardware architecture and historical performance observations.

Do not assume every filename or counter exists unchanged: inspect the current tree and adapt the plan to the actual implementation before coding.
