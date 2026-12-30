#pragma once
#include "Core.h"

// Time axis of the envelope: the audio engine and the graph use the SAME function, so the drawn curve is the one you hear.
struct EnvelopeShape
{
    double a = 0, h = 0, d = 0, r = 0;      // seconds
    float  s = 0;
    double period = 0;                      // trigger interval in Beat mode (seconds), otherwise 0
    double bpm = 120;
    bool   sync = false, usesRelease = false;

    double ahd() const       { return a + h + d; }
    double total() const     { return ahd() + (usesRelease ? r : 0.0); }
    double releaseAt() const { return period > 0 ? juce::jmax (ahd(), period - r) : ahd(); }
    double beats (double sec) const { return sec * bpm / 60.0; }
    double axis() const      { return juce::jmax (period > 0 ? period : total(), sync ? 0.0625 * 60.0 / bpm : 0.001); }
    bool   truncated() const { return period > 0 && total() > period + 1.0e-6; }

    // exponential fall from 1 to 0 that ends exactly at x = 1
    static float fall (double x) { static const double e = std::exp (-4.0); return x >= 1 ? 0.0f : (float) ((std::exp (-4.0 * x) - e) / (1.0 - e)); }

    float level (double t) const
    {
        if (t < a) return (float) (t / a);
        if (t < a + h) return 1.0f;
        if (t < ahd()) return s + (1 - s) * fall ((t - a - h) / d);
        const double ra = releaseAt(); if (t < ra) return s;
        return r <= 0 ? 0.0f : s * fall ((t - ra) / r);
    }
};

struct Envelope : Modulator
{
    enum { sync, att, hold, dec, sus, rel, trig, thr, every, src, depth };
    enum { trigAudio, trigMidi, trigLoop, trigBeat };
    static constexpr float minMs = 0.5f, maxMs = 10000.0f;

    Envelope();
    void reset() override;
    float tick (const ModContext&) override;

    static const juce::StringArray& noteNames();
    static double noteBeats (int index);
    static double seconds (float norm, bool isSync, double bpm);
    static float  nearestNorm (double seconds, bool toSync, double bpm);

    // norm(i): 0..1 value of parameter i (the audio thread passes eff, the UI passes base/live)
    template <typename Fn> EnvelopeShape shapeFrom (Fn&& norm, double bpm) const
    {
        EnvelopeShape e; e.bpm = juce::jmax (1.0, bpm); e.sync = norm (sync) >= 0.5f; const int tm = juce::roundToInt (norm (trig) * 3.0f);
        e.a = seconds (norm (att), e.sync, e.bpm); e.h = seconds (norm (hold), e.sync, e.bpm); e.d = seconds (norm (dec), e.sync, e.bpm); e.r = seconds (norm (rel), e.sync, e.bpm);
        e.s = tm == trigLoop ? 0.0f : juce::jlimit (0.0f, 1.0f, norm (sus)); e.usesRelease = tm != trigLoop && (e.s > 0.0005f || tm == trigMidi);
        if (tm == trigBeat) e.period = SyncDiv::beats (juce::roundToInt (norm (every) * (float) (SyncDiv::names().size() - 1))) * 60.0 / e.bpm;
        return e;
    }

    std::atomic<float> posUi { -1 }, bpmUi { 120 };     // position on the curve (seconds); -1 = not playing
    std::atomic<int>   hits { 0 };                      // trigger counter

private:
    void convertTimes();
    struct Trigger { bool high = false; float env = 0; bool tick (float peak, float thresholdDb, float dt); } at;
    int stage = 0; double t = 0, lastCycle = -1.0e18; float lvl = 0, l0 = 0;
};
