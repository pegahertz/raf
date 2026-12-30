#pragma once
#include "FxBase.h"

struct GrainSample : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<GrainSample>;
    std::vector<float> l, r, overview; double rate = 44100; juce::File file;
};

// Live: the last seconds of the incoming sound.  Sample: a dropped sound file.
struct Granulator : Fx
{
    enum { mode, trig, pos, fpos, spray, scan, ssync, size, sdiv, dens, window, pitch, prnd, midi, rev, spread, flt, cut, res, frz, fb, mixp };
    static constexpr int G = 64, liveBins = 1024 /* power of 2 */, fileBins = 2048; static constexpr float liveSecs = 4.0f, spraySecs = 0.5f, maxSampleSecs = 120.0f;

    Granulator();
    void init() override; void clear() override;
    void process (float* l, float* r, int n, const ChunkInfo&) override;

    // --- message thread ---
    juce::String loadFile (const juce::File&);             // error text; empty on success
    void removeSample();
    GrainSample::Ptr getSample() const { return shown; }
    juce::File wantedFile() const { return wanted; }       // kept in the project even if it cannot be found
    void saveExtra (juce::ValueTree&) const override; void loadExtra (const juce::ValueTree&) override;
    void sweep() override { if (! keep.empty()) collect(); } int heldSamples() const { return (int) keep.size(); }

    // --- audio -> UI ---  The waveform history is always kept (ready when the screen opens); grains are written only while a screen looks (feed)
    std::atomic<float> bins[liveBins] {}, grainPos[G] {}, grainAmp[G] {}, grainRate[G] {}, grainPan[G] {}, scanUi { 0 }; std::atomic<juce::uint32> binTotal { 0 }; std::atomic<int> waveEpoch { 0 }, feed { 0 }; std::atomic<bool> gateUi { false };

private:
    void collect();                                        // free samples that no longer play
    struct Grain { bool on = false, smp = false; double pos = 0; float rate = 1, ph = 0, dph = 0, gl = 0, gr = 0; int win = 0, lobes = 0, taps = 0; float speed = 1, pan = 0; /* speed, pan: for drawing only */ };
    void spawn (Grain&, bool useSample, float len, bool frozen, bool offline); void swapIn (GrainSample::Ptr);
    Grain gr[G]; dsp::DelayLine d[2]; float next = 0, z[2] {}, binPeak = 0; int binCount = 0, uiCount = 0; double scanPos = 0; bool wasGate = false; dsp::Rng rng; dsp::SvfCoef fc; dsp::SvfState fs[2]; dsp::Ramp fbR, norm; int note = 60; bool held[128] {}; int numHeld = 0;
    juce::SpinLock lock; GrainSample::Ptr shown, shared, aud; std::vector<GrainSample::Ptr> keep; juce::File wanted;
};
