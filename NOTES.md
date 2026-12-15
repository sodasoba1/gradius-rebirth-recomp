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

