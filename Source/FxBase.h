#pragma once
#include "Effects.h"
#include "Dsp.h"

// Every built-in effect runs in chunks of at most kChunk (32) samples.
struct Fx : Module
{
    double sr = 44100;
    dsp::Ramp wet;
    void prepare (double s, int) override { sr = s; init(); reset(); }
    void reset() override { wet.reset(); clear(); }
    virtual void init() {}
    virtual void clear() {}
};

// A section that runs at 1x / 2x / 4x. All paths are aligned to the same latency, so changing the quality does not change the latency reported to FL.
// On a live <-> render switch the new path warms up for 64 samples, then takes over within 128. Memory is allocated in prepare only.
struct OverPath
{
    using Over = juce::dsp::Oversampling<float>; static constexpr int warmLen = 64, fadeLen = 128;
    std::unique_ptr<Over> os[2]; DelayComp pad[3]; int lat = 0, cur = -1, old = -1, age = 0;
    static int choice (int q, bool offline) { static const int live[] { 0, 1, 2, 1, 0 }, render[] { 0, 1, 2, 2, 2 }; return (offline ? render : live)[juce::jlimit (0, 4, q)]; }      // order of the Quality list
    static int automatic (bool offline) { return offline ? 2 : 1; }
    void prepare()
    {
        int l[3] {}; for (int q = 0; q < 2; ++q) { os[q] = std::make_unique<Over> (2, (size_t) (q + 1), Over::filterHalfBandPolyphaseIIR, true, true); os[q]->initProcessing (kChunk); l[q + 1] = juce::roundToInt (os[q]->getLatencyInSamples()); }
        lat = juce::jmax (l[1], l[2]); for (int q = 0; q < 3; ++q) pad[q].setLength (lat - l[q]); reset();
    }
    void clear (int q) { if (q > 0 && os[q - 1]) os[q - 1]->reset(); pad[q].reset(); }
    void reset() { for (int q = 0; q < 3; ++q) clear (q); cur = old = -1; age = 0; }

    // core (path, l, r, number of samples, factor): the effect itself.  carry (old, new): moves the effect's state to the new path
    template <typename Core, typename Carry> void process (float* l, float* r, int n, int want, Core&& core, Carry&& carry)
    {
        if (cur < 0) cur = want; else if (want != cur && old < 0) { old = cur; cur = want; age = 0; clear (cur); carry (old, cur); }
        if (old < 0) { run (cur, l, r, n, core); return; }
        float a[kChunk], b[kChunk]; std::copy (l, l + n, a); std::copy (r, r + n, b); run (old, a, b, n, core); run (cur, l, r, n, core);
        for (int i = 0; i < n; ++i) { const float w = dsp::fade (juce::jlimit (0.0f, 1.0f, (float) (age++ - warmLen) / (float) fadeLen)); l[i] = a[i] + (l[i] - a[i]) * w; r[i] = b[i] + (r[i] - b[i]) * w; }
        if (age >= warmLen + fadeLen) old = -1;
    }
private:
    template <typename Core> void run (int q, float* l, float* r, int n, Core& core)
    {
        if (q == 0) core (0, l, r, n, 1);
        else { float* ch[2] { l, r }; juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n); auto up = os[q - 1]->processSamplesUp (blk); core (q, up.getChannelPointer (0), up.getChannelPointer (1), n << q, 1 << q); os[q - 1]->processSamplesDown (blk); }
        pad[q].process (l, r, n);
    }
};
// Effects that live in their own files (list: end of Effects.cpp)
Module* makeFilter(); Module* makeLadder(); Module* makeEq3(); Module* makeFormant(); Module* makeDisperser();     // FxFilter.cpp
Module* makeDrive();                                                                                              // FxDrive.cpp
Module* makeErosion();                                                                                            // FxErosion.cpp
Module* makeCompressor(); Module* makeMultiband(); Module* makeLimiter();                                          // FxDynamics.cpp
Module* makeDelay(); Module* makeReverb();                                                                        // FxSpace.cpp
Module* makeTimeTape(); Module* makeSpectral(); Module* makeGranulator();
Module* makeProEq();                                                                                              // ProEq.cpp
Module* makeTimeShaper();                                                                                         // TimeShaper.cpp
Module* makePitchShifter(); Fx* makeClassicPitch();                                                               // PitchShifter.cpp; the Classic engine is in Effects.cpp
