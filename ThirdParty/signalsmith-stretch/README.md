# signalsmith-stretch

Polyphonic pitch shifting used by the `Poly` modes of Raf's Pitch Shifter (`Source/PitchShifter.cpp`).

| Files | Project | Version | License |
| --- | --- | --- | --- |
| `signalsmith-stretch.h` | https://github.com/Signalsmith-Audio/signalsmith-stretch | 1.4.0 | MIT, `LICENSE.txt` |
| `signalsmith-linear/fft.h`, `signalsmith-linear/stft.h` | https://github.com/Signalsmith-Audio/linear | 0.6.4 (the version stretch 1.4.0 pins) | MIT, `signalsmith-linear/LICENSE.txt` |

One line differs from upstream: `signalsmith-stretch.h` reserves `bands + 1` spectral peaks instead of `bands/2`. The original size is one too small for an odd band count, so dense noise could allocate memory on the audio thread (marked with `// Raf:`). Everything else is unmodified. The optional platform FFT back ends are not included, so the built-in FFT is used.
