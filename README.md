# Raf

**A complete patch and modulation ecosystem for FL Studio.** Windows VST®3, 64-bit. Free forever, open source under the AGPLv3.

![Raf, dark theme](docs/assets/raf-dark.png)

| Light FL theme | Pro EQ, large editor | Spectral FX with scale lock |
|---|---|---|
| ![Raf with a light FL Studio theme](docs/assets/raf-light.png) | ![Pro EQ large editor](docs/assets/raf-proeq.png) | ![Spectral FX large editor](docs/assets/raf-spectral.png) |

Raf runs up to seven effect lanes in series, in parallel, split into 3-4 frequency bands or split into Mid and Side. It has 34 built-in modules, loads your own VST3 effects next to them, and lets eight macros and up to 24 modulators move almost every knob. 26 of the 34 modules add no latency.

Version 2.7.0 · [Website](https://pegahertz.github.io/raf/) · [Download](https://github.com/pegahertz/raf/releases/latest) · [User manual](https://pegahertz.github.io/raf/manual.html) · [Türkçe](README.tr.md)

## What it does in FL Studio

- **Routing.** Lanes in series or parallel, 3-4 band Multiband (minimum or linear phase), Mid/Side. Parallel paths are latency-aligned.
- **Your VST3 effects inside the rack.** Embedded in Raf's window or in their own, with their knobs on the card. Plugins are not scanned at startup: a plugin is loaded only when you pick it.
- **Native automation.** Macros, Dry/Wet, Output and the lane controls are FL parameters. Right-click a knob and FL's own menu (Create automation clip, Link to controller...) is there. 16 Host Params open any other knob to FL.
- **FL theme sync.** Raf can take its colours from the FL Studio theme in use, or from any `.flstheme` file.
- **Keyboard.** Space starts and stops FL while Raf has the focus. Ctrl+Z and Ctrl+Y undo and redo in Raf.
- **Modulation.** LFO with a drawable shape, Envelope, Follower, Step Seq, Pitch Tracker and MIDI. Targets are the knobs of the modules and of hosted VST3 effects, lane Gain, Pan and Mix, the Multiband split points, Dry/Wet, Output and the modulators themselves.
- **Low latency.** Measured at 48 kHz: 26 modules add 0 samples, Drive, Filter and Ladder Filter 6 samples, Time Shaper and Time / Tape 40, Limiter 87 (1.8 ms, True Peak included). Thru-Zero in Flanger is a choice and adds 96. Only Spectral FX (43 ms) and the Poly modes of Pitch Shifter (150 ms) are slow; its Classic mode adds nothing. Linear Phase in Pro EQ and Multiband is optional.
- **Live mode.** One button for playing and recording: Pitch Shifter plays in Classic, linear phase becomes minimum phase, Spectral FX and Protect step aside. A rack with 248 ms of latency plays with 0.1 ms. No setting changes, and FL renders with the full engines.
- **Pro EQ made for the mouse.** Pull a new band out of the curve, see what a double-click would add before you click, drag Range beside the node. Dynamic bands duck to the sidechain (Full or Band), drawn in the spectrum as its own line. Auto Release is back within 30 ms of a short hit and slower after long passages.
- **Monitoring.** Latency-aligned Delta on every module and on the output, one-shot loudness Match, oscilloscope with correlation meter, X/Y pad for two macros.
- **Fuse.** A guard at the very end of the chain that is always on: it silences NaN/Inf samples and keeps the output below +18 dBFS. Below +15 dBFS it does not change a single bit.

## Install

Raf is tested in FL Studio 2026 on Windows 11. There is no macOS or Linux build and no VST2 build.

**Installer**

1. Close FL Studio and run `Raf-Setup.exe`. It copies `Raf.vst3` to `C:\Program Files\Common Files\VST3`.
2. The installer is not code-signed, so Windows SmartScreen will warn about an unknown publisher. Choose **More info > Run anyway**. If you would rather check the file first, compare its SHA-256 with `SHA256SUMS.txt` on the [release page](https://github.com/pegahertz/raf/releases/latest):

   ```powershell
   Get-FileHash .\Raf-Setup.exe -Algorithm SHA256
   ```

3. In FL Studio: **Options > Manage plugins > Find installed plugins**. Raf appears among the effects.

**Portable**

Unpack `Raf-VST3.zip` and either copy the whole `Raf.vst3` folder to `C:\Program Files\Common Files\VST3`, or run `install.ps1`, which does the same and asks for administrator rights.

To remove Raf, uninstall it in Windows Settings or delete the `Raf.vst3` folder. Your patches stay in `%APPDATA%\Raf`.

## Patches

Raf comes with 24 factory patches and an empty Init.

To add a patch or a downloaded pack, click the patch name (**Patch Browser**), then **Open folder**, and copy the `.rafpatch` files into `User`. Sub-folders are read too. The category shown in the browser is stored inside the patch, not taken from the folder. A `.rafpatch` is plain XML and holds the whole rack.

## Modules and how they work

| Module | Method | Oversampling / anti-aliasing | Known limits |
|---|---|---|---|
| Filter | SVF 12-24 dB, ZDF ladder, 3-band formant; tanh drive in front | Drive: 2x, 4x in a render, ADAA | The ladder type saturates at 1x; use Ladder Filter for high drive |
| Ladder Filter | 4-pole ZDF ladder, tanh in every stage, solved in two passes per sample. Sings as a clean sine at full Reso | Whole filter 2x, 4x in a render | Above +24 dB of drive aliasing can be heard live |
| 3-Band EQ | SVF shelf, bell, shelf | Not needed (linear) | Curves narrow close to Nyquist |
| Pro EQ | 12 bands. Matched biquads after Vicanek; partitioned FFT convolution in Linear Phase | Not needed (linear) | At most 0.9 dB off the analogue curve at 18 kHz. Linear Phase can pre-ring on kicks and adds 32 / 53 / 96 ms |
| Formant Filter | 4 parallel band-pass filters summed with alternating signs, a bandwidth of its own for each formant, moving between 5 vowels | Not needed | Fixed vowel table, not a model of the vocal tract |
| Comb Filter | Cubic read, damped feedback | 1x tanh as a ceiling | Saturates only at very high level |
| Resonator | 4 tuned delay lines (Karplus-Strong type) | Not needed | The cubic read dulls very high notes |
| Disperser | 4-32 second-order all-passes in series | Not needed | |
| Drive | 12 curves, 1-3 stages, tilt, DC blocker | First-order ADAA with exact antiderivatives, on top of 1x / 2x / 4x / Auto (polyphase IIR) | 7 kHz sine at +30 dB with 2x: folded components at -42 to -52 dB, Rectify -24 dB, Fold and Sine -15 dB (choose 4x). Crush has no ADAA |
| Bitcrush | Sample and hold, quantisation | None | Aliasing is the effect |
| Erosion | Audio-rate modulation of a delay shorter than 1 ms, by a sine, noise or stereo noise | None | The cubic read softens slightly above 6 kHz |
| Compressor | Clean: feed-forward VCA. FET: 1176-style feedback detector, 20 µs fastest attack. Opto: LA-2A-style RMS detector with two-stage release. SC HPF 24 dB/oct | None (1x) | Models of the behaviour, not of the circuits. No look-ahead |
| Multiband OTT | 3 bands LR4, upward and downward compression. Band gains glide (0.3 / 0.7 ms) and the lifted part has a soft ceiling, so the gain itself does not click | None (1x) | Fixed ratios |
| Limiter | 1 ms look-ahead, monotonic queue, two-stage release. True Peak reads the wave between the samples at 4x | 4x detector (48-tap Kaiser sinc) | True Peak keeps 0.45 dB in reserve below the ceiling |
| Gate | Peak gate with hysteresis and hold | None | No look-ahead |
| Transient Shaper | Separate detectors for Attack and Sustain | None | No look-ahead |
| Trance Gate | 16 steps locked to the tempo | Not needed | |
| Chorus / Flanger / Phaser | 3 voices, each with its own rate / cubic read, optional Thru-Zero / 2-12 first-order all-passes | 1x tanh in the feedback of Flanger and Phaser | Saturate a little at high feedback. Chorus rounds off the top of the wet sound |
| Pitch Shifter, Poly | Phase-locked STFT (signalsmith-stretch) | Not needed | 150 ms latency, reported to FL. Sharp hits spread a little |
| Pitch Shifter, Classic | Two overlapping read heads, no latency | 8th-order low-pass when shifting up | Chords and short grains tremble |
| Frequency Shifter | IIR Hilbert pair, single sideband | None | Highs pushed past Nyquist fold back |
| Ring Mod | Sine, triangle, square or sidechain | Square: polyBLEP | Sidebands above Nyquist fold back |
| Delay | Stereo, ping-pong, tape; reverse read | 1x tanh | Repeats saturate at high level |
| Reverb | 8-line feedback delay network, Hadamard matrix, a separate LFO for each line, early reflections. Hall, Plate, Room, Shimmer | Not needed | Pitch slides while Size is moved. The octave in Shimmer comes from two read heads, so it flutters slightly |
| Granulator | Up to 64 grains, live input or a sound file | Band-limited sinc when pitched up | Dense, high clouds use a lighter kernel live, never in a render |
| Spectral FX | 2048-point STFT: freeze, blur, shift, formant, gate; lock to 13 scales and chords | Not needed | 2047 samples latency. Hits spread |
| Time Shaper | Two drawn curves drive a read head and a level, locked to the bar | Band-limited sinc | 40 samples latency, 4 bars at most |
| Time / Tape | Variable speed read head | Band-limited sinc | 40 samples latency |
| Stutter / Reverser / Tape Stop | Tempo-synced repeat / backwards slices / slowing read head | Cubic read; Stutter uses a band-limited sinc when pitched up | Reverser is 1 dB down at 12 kHz between two samples |
| Gain / Stereo | Gain, pan, invert / width, Mid and Side level, Haas, bass mono | Not needed | |

Projects saved before 2.7 open with the engines of their own version and sound the same. To give a module its 2.7 engine, right-click the card's title and choose **New sound engine**.

Latency is reported to FL Studio and compensated there. The reported value is the sum of all lanes, so changing the routing never moves the song; with latency in several parallel lanes it is higher than strictly needed.

## Build from source

You need Windows, Visual Studio 2022 or newer with "Desktop development with C++", and CMake 3.22 or newer. JUCE 9.0.7 is downloaded on the first configure; pass `-DJUCE_DIR_PATH=<folder>` to use a copy you already have.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target Raf_VST3 RafTests
```

The plugin is written to `build\Raf_artefacts\Release\VST3\Raf.vst3`.

`build.ps1` does the same with the CMake and Ninja that come with Visual Studio. Releases are built with `build.ps1 -Toolset 14.44 -Sdk 10.0.22621.0` (Visual Studio 2022): with another compiler or Windows SDK the plugin works, but its calculations round differently and some bit-exact tests can fail. `package.ps1` makes the zip, the installer (if [Inno Setup](https://jrsoftware.org/isinfo.php) is installed) and their checksums.

### Tests

`RafTests.exe <section>` runs one section, `test.ps1` runs all of them and `test.ps1 -Ci` runs the ones that need neither a desktop nor other plugins. CI uses the last one.

- `compat <old Raf.vst3>` loads projects saved by an older release and compares the sound sample by sample. Every release since 1.0.0 has to give a difference of 0.000000.
- `blowup` runs every module at extreme gain with NaN, Inf and +100 dB input, and counts allocations on the audio thread.

### Changing the code

- A new effect is a struct derived from `Fx` in its own `.cpp`, declared in `FxBase.h` and listed at the end of `Source/Effects.cpp`. Its card, saving and stress test come for free.
- Do not add DSP code to `Effects.cpp` itself. With `/fp:fast` the compiler may then round the older effects in that file differently, and old projects change. Run `compat` after every DSP change.
- Do not rename parameter ids in `PluginProcessor.cpp` and do not reorder choice lists: FL projects depend on both. If a list has to grow, translate old values in `upgradeModules` in `Source/Rack.cpp`.
- If you change a factory patch, raise `kFactoryVersion` in `Source/PatchLibrary.cpp`.
- Only FL's `TFruityLoopsMainForm` and `TPluginForm` windows turn Space into play and stop. The hand-over is in `HostKeys` (`Source/ValueBox.cpp`); test it in FL Studio itself if you change it.

## Free forever, and how to support it

Raf is free and stays free: no paid version, no trial, no locked module. Donors get a separate bonus pack as a thank-you, with extra presets for Raf and Sound Design, an FL Studio template. It is not out yet; the link will be on the [website](https://pegahertz.github.io/raf/#support). The pack is not part of this repository and not covered by its licence.

## Licence

Raf is licensed under the [GNU Affero General Public License v3.0](LICENSE). It uses JUCE under the AGPLv3 as well. The other components are listed in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).


VST is a registered trademark of Steinberg Media Technologies GmbH. FL Studio is a trademark of Image-Line. Raf is not affiliated with or endorsed by either of them. "1176" and "LA-2A" are named only to describe the kind of compressor a mode is modelled on.
