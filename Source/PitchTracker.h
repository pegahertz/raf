#pragma once
#include "Core.h"

// Monophonic pitch detector: McLeod Pitch Method (P. McLeod, G. Wyvill, "A Smarter Way to Find Pitch", ICMC 2005).
// Works on a decimated copy (about 12 kHz) of the sound; does not touch the audio path and adds no latency.
// The comparison window is proportional to the period searched for: high notes are read quickly with a short window, subs accurately with a long one.
class PitchDetector
{
public:
    void prepare (double sampleRate);
    void reset();
    bool push (const float* l, const float* r, int n, float minHz, float maxHz);      // true: a new analysis was made
    bool rooted (float hz) const;                       // is the fundamental or its first harmonic really there (rules out the common sub-period of chords)

    float hz = 0, clarity = 0;                          // last analysis. hz 0: no readable pitch

private:
    struct Section { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; float tick (float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    static Section design (bool highPass, double hz, double q, double rate);
    void analyse (float minHz, float maxHz);
    int  windowFor (int lag) const { return juce::jmax (shortest, lag + lag / 2); }
    const float* newest() const { return ring.data() + at + kSize; }       // the last kSize samples lie contiguously just before this address

    static constexpr int kSize = 2048, kMaxLag = 800, kHop = 64;
    std::vector<float> ring = std::vector<float> (2 * kSize), energy = std::vector<float> (kSize + 1), nsdf = std::vector<float> (kMaxLag + 2);
    std::vector<int> peaks = std::vector<int> (kMaxLag);
    Section low[2], high; double rate = 12000; float highHz = 0;
    int step = 4, skip = 0, at = 0, due = 0, shortest = 96;
};

// Pitch Tracker -> frequency: an amount of 100% follows the pitch one to one. With the knob at the bottom the target is the note itself; turning it up moves the target above it by the same ratio
namespace PitchLink
{
    inline bool applies (const ParamDef& d) { return d.inNotes || (d.scale == Scale::log && d.unit == "Hz" && d.max >= 1000); }
    inline float scale (const ParamDef& d)  { return d.inNotes ? 1.0f / (d.max - d.min) : 1.0f / (12.0f * std::log2 (d.max / d.min)); }
    inline float offset (const ParamDef& d) { return d.inNotes ? -d.min * scale (d) : -(69.0f + 12.0f * std::log2 (d.min / 440.0f)) * scale (d); }
}

struct PitchTracker : Modulator
{
    enum { src, conf, smooth, lo, hi, depth };
    PitchTracker();
    void  prepare (double sampleRate) override { det.prepare (sampleRate); reset(); }
    void  reset() override;
    float tick (const ModContext&) override;
    bool  tracksPitch() const override { return true; }

    static float noteOf (float hz) { return 69.0f + 12.0f * std::log2 (hz / 440.0f); }
    static juce::String noteName (float note);              // "F#1"

    std::atomic<float> clarityUi { 0 };
    std::atomic<bool>  knownUi { false }, holdUi { true };      // knownUi: at least one note was read; holdUi: nothing readable now, the last note is held

private:
    void decide();
    PitchDetector det; float target = 48, candidate = 0; int votes = 0, misses = 0; bool known = false;
};
