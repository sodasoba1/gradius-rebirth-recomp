# Nintendo Switch port

The Switch work is isolated on the `switch-port` branch. The desktop `main`
branch remains the upstream baseline.

## Current source facts

- The PPC recompiler output is already committed under `src/gen`; the Switch
  build should consume that output and must not require a game WAD in CI.
- The GX implementation is a custom GX FIFO / vertex / TEV implementation
  rendered through OpenGL. It is not the WiiCompiled/Aurora renderer.
- `gl_platform_sdl.cpp` is the interactive desktop platform backend.
  `gl_platform_egl.cpp` is a headless Linux test backend: it has no visible
  presentation path and its audio consumer is only a timing/test sink.
- Desktop builds retain the fixed guest base at `0x10000000000`. The Switch
  path now selects a 4 GiB window dynamically from Horizon code memory and
  maps only the actual Wii backing stores: MEM1 (24 MiB), MEM2 (64 MiB) and
  locked L1 cache (64 KiB). The backing allocations are 2 MiB aligned and are
  mapped with `svcMapProcessCodeMemory`, then made read/write with
  `svcSetProcessMemoryPermission`. The guest base is published through
  `g_guest_mem`; the existing `xl()` alias folding and MMIO accessors remain
  in place. The Switch path requires the relevant syscall hints and title
  takeover; it deliberately fails with a diagnostic if those capabilities
  are unavailable.
- The runtime uses C++ threads, condition variables, filesystem, signals,
  POSIX mapping, and Linux-specific process-path / timer calls. Each platform
  dependency needs an explicit Horizon implementation or a verified portlib.

## Milestones

1. **Toolchain and GL probe** — produce a small NRO using devkitA64/libnx and
   test EGL context creation, OpenGL 3.3, GLSL 330, RGBA8 FBOs and GL sync.
2. **Guest memory backing (implementation added; hardware verification pending)** —
   dynamically reserve the 4 GiB Horizon code-memory window and map the three
   Wii backing regions. Verify syscall availability, mapping, permissions,
   memory contents and cleanup on a real Switch under title takeover.
3. **Platform services** — add Switch implementations for display/context,
   HID input, audio output, timing, paths/configuration and shutdown.
4. **Runtime build** — compile the existing generated C++ and HLE/runtime
   against libnx, fixing actual AArch64 and Horizon incompatibilities.
5. **Game boot** — load user-supplied extracted game data from SD, reach title
   screen, then verify controls, audio, save data and gameplay.
6. **Performance and packaging** — profile real hardware, tune clocks and
   rendering, and publish an NRO only after on-device testing.

## Graphics decision

The initial test is an EGL/OpenGL probe rather than an immediate Deko3D rewrite.
The current GX renderer requests desktop OpenGL 3.3 / GLSL 330 and uses FBOs,
shader programs and sync objects. A Switch Mesa build may provide a closer API
match, but the exact driver, EGL surface model and context/thread behaviour
must be measured on the target hardware. Deko3D remains a possible later
backend if the GL route proves unsuitable.

## Build probe locally

Use a Switch devkitPro environment with libnx and Switch Mesa installed:

```sh
make -C switch
```

The resulting `switch/gradius-switch-probe.nro` is a capability test only.
It is not the game port and does not contain game data.


## Horizon guest-memory implementation

The Switch implementation deliberately follows the proven flat-window approach
used by the Super Paper Mario Switch recompilation, but is reduced to Gradius's
actual memory layout. Gradius has three backing regions totalling 88.0625 MiB;
it does not allocate 4 GiB of physical RAM. Its uncached Wii aliases are folded
by `xl()`, so no additional mirror mappings are required.

The implementation lives in `switch/source/guest_memory.cpp`. The Switch
probe compiles and exercises this module, and `runtime.cpp` calls its public
interface under `__SWITCH__`; the eventual full-runtime build must also link
this source file. It reserves the 4 GiB virtual
window plus alignment slack, aligns the usable base to 2 MiB, allocates each
backing store at 2 MiB alignment, maps it at its guest address, and applies
read/write permission. It checks the required SVC hints before allocating.
Partial failures unwind already-mapped stores in reverse order. Successful
initialization registers cleanup with `atexit`.

The guest regions total 88.0625 MiB of guest-visible memory. Because the
64 KiB locked-cache store is allocated at 2 MiB alignment, the current three
backing allocations reserve 90 MiB of heap. The Switch probe initializes this
memory manager, writes and reads a test byte in each of MEM1, MEM2 and the
locked-cache region, then releases the mappings before running the graphics test. Run it with title takeover; album
applet mode is expected to report that the required SVC capabilities are not
available.

This is a source-level port only at this stage. It has not yet been compiled
against the Switch toolchain or exercised on hardware. In particular, the
availability of the mapping SVCs depends on the NRO launch environment.
