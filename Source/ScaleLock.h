#pragma once
#include <juce_dsp/juce_dsp.h>

// The scale / chord lock of Spectral FX. Each component of an STFT frame is judged by its true frequency, read from the phase advance,
// and not by the bin it falls into, so bass notes closer together than the bin spacing (23 Hz) are separated too.
//   Below the split frequency: each allowed note is rebuilt as a single component that carries its own phase; its level is followed at a speed
//   that suits the note's width, and on sudden entries phase and level come from the sound (a sound in tune passes unchanged).
//   Above it: each peak moves to the nearest allowed note with its surroundings, phase-coherent; the timing of hits is preserved.
// At a distance of d semitones from an allowed note a component is reduced by 6 d^2 dB. All memory is inside the object: no allocation on the audio thread.
struct ScaleLock
{
    using C = juce::dsp::Complex<float>; static constexpr int N = 2048, B = N / 2 + 1, hop = N / 4, notes = 140;      // notes: MIDI numbers

    static juce::StringArray scaleNames(); static juce::StringArray rootNames(); static int steps (int scale);      // steps: 12-bit step mask
    static bool allows (int scale, int root, int note) { return ((steps (scale) >> ((note - root + 144) % 12)) & 1) != 0; }

    void prepare (double sampleRate); void clear();
    void process (C* l, C* r, int scale, int root, float amount);      // in place; amount 0..1
    float power (int note) const { return amp[0][note] * amp[0][note] + amp[1][note] * amp[1][note]; } float splitHz() const { return split * (float) sr / N; }

private:
    void tables (int scale, int root); int nearest (float note) const;
    double sr = 44100; int curScale = -1, curRoot = -1, before[notes + 1] {}, after[notes + 1] {}; float split = 0, bin[notes] {}, speed[notes] {}, amp[2][notes] {}, phase[2][notes] {}, around[notes] {};      // around: short average of the energy around the note
    float rot[B] {}, rotNext[B] {}, hz[B] {}, pitch[B] {}, pow[B] {}; C last[2][B] {}, out[2][B] {};
};
