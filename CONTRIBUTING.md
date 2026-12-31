# Contributing

Bug reports are welcome as [issues](https://github.com/pegahertz/raf/issues). Include the Raf and FL Studio versions and, if you can, the patch that shows the bug. Security problems go through [SECURITY.md](SECURITY.md).

For anything larger than a fix, open an issue before you write code. Contributions are licensed under the AGPLv3, like the rest of Raf.

## Build

You need Windows, Visual Studio 2022 or newer with "Desktop development with C++", and CMake 3.22 or newer.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target Raf_VST3 RafTests
```

`build.ps1 -Toolset 14.44 -Sdk 10.0.22621.0` builds the way releases and CI do. Use it before you compare sound: another compiler or Windows SDK rounds differently.

## Test

`RafTests.exe <section>` runs one section. `test.ps1` runs all of them and opens windows; `test.ps1 -Ci` runs what CI runs, without a desktop or other plugins.

A change is ready when these hold:

1. **Old projects sound the same.** `RafTests.exe compat <old Raf.vst3>` reports a difference of `0.000000` against every release since 1.0.0. If a sound has to change, put it behind a new engine setting and let old projects keep the old one.
2. **The audio thread neither allocates nor waits.** Allocate in `prepare()` or while the graph is built. In `process()` take locks only with a try-lock and keep a path for the case that it fails. The tests count allocations.
3. **Latency is exact.** A module's latency has to match its real delay to the sample.
4. **`pluginval` passes at strictness level 10.**
5. **The change has a test** that fails without it.

## Things that break old projects

- Do not add DSP code to `Source/Effects.cpp`. With `/fp:fast` the compiler may then round the older effects in that file differently. A new effect is a struct derived from `Fx` in its own `.cpp`, declared in `FxBase.h` and listed at the end of `Effects.cpp`. Its card, saving and stress test come for free.
- Do not rename parameter ids in `PluginProcessor.cpp` and do not reorder choice lists. If a list has to grow, translate old values in `upgradeModules` in `Source/Rack.cpp`.
- If you change a factory patch, raise `kFactoryVersion` in `Source/PatchLibrary.cpp`.

## Other rules

- Every path that reaches the VST3 loader goes through `PluginHost::locate`.
- Only FL's `TFruityLoopsMainForm` and `TPluginForm` windows turn Space into play and stop. The hand-over is in `HostKeys` (`Source/ValueBox.cpp`); test it in FL Studio itself if you change it.
