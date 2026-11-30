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
- `runtime.cpp` currently reserves a 4 GiB virtual guest address range at the
  hard-coded host address `0x10000000000`, then commits Wii MEM1/MEM2 and
  locked-cache regions. This assumption must be replaced for Horizon; simply
  compiling the existing runtime for AArch64 is not a Switch port.
- The runtime uses C++ threads, condition variables, filesystem, signals,
  POSIX mapping, and Linux-specific process-path / timer calls. Each platform
  dependency needs an explicit Horizon implementation or a verified portlib.

## Milestones

1. **Toolchain and GL probe** — produce a small NRO using devkitA64/libnx and
   test EGL context creation, OpenGL 3.3, GLSL 330, RGBA8 FBOs and GL sync.
2. **Guest memory** — design a Horizon-compatible guest address space. The
   current 4 GiB fixed mapping is a known blocker and must not be hidden behind
   a compile-only workaround.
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
