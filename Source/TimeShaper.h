#pragma once
#include "FxBase.h"
#include "Mseg.h"

// Two curves locked to the tempo. Time: how far the read head is behind the live sound (0 = live, 1 = one loop length back); its slope sets the speed:
// flat = normal, slope 1/2 = half speed, slope 2 = reverse, a step = repeat. Volume: the level at that moment.
// When the curve jumps a second head starts to enter from the new place 3.5 ms earlier; the crossfade ends exactly at the jump, so the attack of a hit stays intact.
class TimeShaper : public Fx
{
public:
    enum { tpat, tlen, tmix, vpat, vlen, vmix, tcus, vcus }; enum { time, volume };
    struct Pattern { const char *name, *group; int len; Mseg::Points pts; };      // len: 0..3 = 1/2, 1, 2, 4 bars
    static const std::vector<Pattern>& patterns (int which);
    static double beats (int len) { return (double) (2 << juce::jlimit (0, 3, len)); }
    static constexpr int LAT = 40;

    TimeShaper();
    int  latency() const override { return LAT; }
    void init() override; void clear() override; void process (float*, float*, int, const ChunkInfo&) override;
    void saveExtra (juce::ValueTree&) const override; void loadExtra (const juce::ValueTree&) override;

    // --- UI (message thread) ---
    Mseg curve[2]; std::atomic<int> native[2] { { 1 }, { 1 } };      // hand-drawn curves and their own lengths
    std::atomic<float> phase[2] { { -1 }, { -1 } };                 // playing position, 0..1
    bool custom (int w) const { return params[w == time ? tcus : vcus]->base >= 0.5f; }
    const Pattern& pattern (int w) const { auto* p = params[w == time ? tpat : vpat].get(); return patterns (w)[(size_t) p->def.toValue (p->live)]; }
    const Mseg::Points& points (int w) const { return custom (w) ? curve[w].get() : pattern (w).pts; }
    int  length (int w) const { auto* p = params[w == time ? tlen : vlen].get(); const int k = (int) p->def.toValue (p->live); return k > 0 ? k - 1 : custom (w) ? native[w].load() : pattern (w).len; }
    void makeCustom (int w);                                        // copies the playing pattern into the drawable curve
    static Mseg::Points flat (int w) { const float y = w == time ? 0.0f : 1.0f; return { { 0, y }, { 1, y } }; }

private:
    using Kernel = dsp::Sinc<8>;
    struct Cursor      // reads the curve from left to right and remembers its segment
    {
        const MsegPoint* p = nullptr; int n = 0, i = 0; void set (const MsegPoint* q, int k) { if (q != p || k != n) { p = q; n = k; i = 0; } }
        double at (double x); bool isFlat (float y) const { for (int k = 0; k < n; ++k) if (! juce::exactlyEqual (p[k].y, y)) return false; return true; }
    };
    void read (double lag, double rate, float& a, float& b) const;
    dsp::DelayLine d[2]; DelayComp dry; Mseg::Reader own[2]; Cursor now, ahead, vol; int valid = 0;
    double beat = 0, lagA = LAT, lagB = LAT, seen = LAT, rateA = 1, rateB = 1, rateN = 1; int mode = 0, age = 0; bool cold = true, landed = false; float still = 1, slew = 1, gain = 1;
};
