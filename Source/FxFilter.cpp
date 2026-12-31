#include "Fx27.h"

#ifdef _MSC_VER
 #define RAF_APART __declspec(noinline)      // keeps new code out of the older loops, whose sound has to stay the same bit for bit
#else
 #define RAF_APART __attribute__((noinline))
#endif

using namespace dsp;

namespace
{
// Zero-delay feedback (ZDF) 4-pole ladder; the feedback path saturates through tanh
struct LadderCore
{
    float z[2][4] {};
    void reset() { juce::zeromem (z, sizeof (z)); }
    float tick (int c, float in, float g, float k, int type)
    {
        auto* s = z[c]; const float inv = 1.0f / (1 + g), G = g * inv, G2 = G * G, S = inv * (G2 * G * s[0] + G2 * s[1] + G * s[2] + s[3]);
        const float u = softClip ((in * (1 + 0.5f * k) - k * S) / (1 + k * G2 * G2)); float y[4], x = u;
        for (int p = 0; p < 4; ++p) { const float v = (x - s[p]) * G; y[p] = v + s[p]; s[p] = y[p] + v; x = y[p]; }
        switch (type) { case 0: return y[3]; case 1: return y[1]; case 2: return 4 * (y[1] - 2 * y[2] + y[3]); default: return u - 4 * y[0] + 6 * y[1] - 4 * y[2] + y[3]; }
    }
};

// Formants of A E I O U (Hz) and their gains
static const float vowF[5][4] { { 730, 1090, 2440, 3400 }, { 530, 1840, 2480, 3500 }, { 270, 2290, 3010, 3700 }, { 570, 840, 2410, 3300 }, { 300, 870, 2240, 3200 } };
static const float vowA[5][4] { { 1, 0.5f, 0.2f, 0.1f }, { 1, 0.45f, 0.3f, 0.12f }, { 1, 0.35f, 0.3f, 0.15f }, { 1, 0.5f, 0.1f, 0.06f }, { 1, 0.3f, 0.08f, 0.05f } };

template <int Bands> struct FormantCore
{
    SvfCoef c[Bands]; SvfState s[2][Bands]; Ramp amp[Bands]; float a[Bands] {};
    void reset() { for (auto& x : c) x.reset(); for (auto& ch : s) for (auto& x : ch) x.reset(); for (auto& x : amp) x.reset(); }
    void to (float vowel, float semis, float q, double sr, int n)
    {
        const float p = vowel * 4.0f; const int i = juce::jlimit (0, 3, (int) p); const float t = p - (float) i, sh = std::pow (2.0f, semis / 12.0f);
        for (int k = 0; k < Bands; ++k) { c[k].to (vowF[i][k] * std::pow (vowF[i + 1][k] / vowF[i][k], t) * sh, q, sr, n); amp[k].to (dsp::mix (vowA[i][k], vowA[i + 1][k], t) * 2.2f, n); }
    }
    void next() { for (int k = 0; k < Bands; ++k) { c[k].next(); a[k] = amp[k].next(); } }
    float tick (int ch, float x) { float o = 0; for (int k = 0; k < Bands; ++k) { auto& st = s[ch][k]; st.tick (c[k], x); o += st.bp * c[k].k * a[k]; } return o; }
};

//==============================================================================
struct Filter : Fx
{
    enum { type, slope, cut, res, vowel, shift, drive, mixp }; enum { ladder = 5, formant = 6 };
    SvfCoef c[2]; SvfState s[2][2]; LadderCore lad; FormantCore<3> fm; Ramp gR, drv, amt, kR; AdaaTanh sat[3][2]; OverPath over; DelayComp dry; bool wasDriven = false; int last = -1, lastStages = 2;
    Filter()
    {
        add (P::choice ("type", "Type", { "LP", "HP", "BP", "Notch", "Peak", "Ladder", "Formant" }, 0));
        add (P::choice ("slope", "Slope", { "12 dB", "24 dB" }, 1).condAny ("type", { 0, 1, 2, 3, 4 }));
        add (P::log ("cut", "Cutoff", 20, 20000, 20000, "Hz").condAny ("type", { 0, 1, 2, 3, 4, 5 })); add (P::pct ("res", "Reso", 0.15f));
        add (P::pct ("vowel", "Vowel", 0).cond ("type", formant)); add (P::lin ("shift", "Shift", -12, 12, 0, "st").cond ("type", formant));
        add (P::lin ("drive", "Drive", 0, 30, 0, "dB")); add (P::pct ("mix", "Mix", 1));
    }
    void clear() override { for (auto& x : c) x.reset(); for (auto& ch : s) for (auto& x : ch) x.reset(); lad.reset(); fm.reset(); gR.reset(); drv.reset(); amt.reset(); kR.reset(); for (auto& p : sat) for (auto& x : p) x.reset(); over.reset(); dry.reset(); wasDriven = false; last = -1; lastStages = 2; }
    // From 12 to 24 dB: the first stage still holds what it heard long ago. It starts from the sound of this moment instead, so its output joins without a step
    RAF_APART void wake (int t, float x, float y) { for (int k = 0; k < 2; ++k) { s[k][0].reset(); if (t == 0) s[k][0].s2 = k ? y : x; } }
    void init() override { over.prepare(); dry.setLength (over.lat); }
    int latency() const override { return over.lat; }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const int t = ch (type), stages = ch (slope) + 1, group = t <= 4 ? 0 : t; const float rs = v (res), q = 0.6f + 14.0f * rs * rs, hz = v (cut);
        if (group != last) { if (last >= 0) { if (group == 0) { for (auto& x : c) x.reset(); for (auto& k : s) for (auto& x : k) x.reset(); } else if (group == ladder) { lad.reset(); gR.reset(); kR.reset(); } else fm.reset(); } last = group; }
        if (group == 0) { if (stages == 2) c[0].to (hz, 0.6f + 0.35f * rs, sr, n); else c[0].reset(); c[1].to (hz, q, sr, n); }
        else if (group == ladder) { gR.to (tanHz (hz, sr), n); kR.to (rs * 4.2f, n); }
        else fm.to (v (vowel), v (shift), 3.0f + 17.0f * rs, sr, n);
        const float dd = v (drive), gT = db (dd); amt.to (juce::jmin (1.0f, dd / 2.0f), n); wet.to (v (mixp), n); const bool driven = dd > 0.01f || amt.cur > 0; float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); dry.process (dl, dr, n);
        // The saturation runs at 2x (4x in a render) with ADAA; at Drive 0 only the same latency is applied
        if (driven)
        {
            if (! wasDriven) { over.reset(); for (auto& p : sat) for (auto& x : p) x.reset(); }
            over.process (l, r, n, OverPath::automatic (ci.offline), [&] (int q, float* a, float* b, int N, int) { Ramp g = drv; g.to (gT, N); for (int i = 0; i < N; ++i) { const float k = g.next(), m = 1.0f / std::sqrt (k); a[i] = sat[q][0].tick (a[i] * k) * m; b[i] = sat[q][1].tick (b[i] * k) * m; } }, [&] (int from, int to) { for (int k = 0; k < 2; ++k) sat[to][k] = sat[from][k]; });
        }
        wasDriven = driven; drv.set (gT); if (stages != lastStages) { if (stages == 2) wake (t, driven ? l[0] : dl[0], driven ? r[0] : dr[0]); lastStages = stages; }
        for (int i = 0; i < n; ++i)
        {
            const float w = wet.next(), a = amt.next(); float lg = 0, lk = 0; if (group == 0) { if (stages == 2) c[0].next(); c[1].next(); } else if (group == ladder) { lg = gR.next(); lk = kR.next(); } else fm.next();
            for (int k = 0; k < 2; ++k)
            {
                float* b = k ? r : l; const float clean = (k ? dr : dl)[i]; float x = driven ? dsp::mix (clean, b[i], a) : clean;
                if (group == ladder) x = lad.tick (k, x, lg, lk, 0); else if (group == formant) x = fm.tick (k, x);
                else for (int j = 2 - stages; j < 2; ++j)
                {
                    auto& f = s[k][j]; f.tick (c[j], x); const float bpn = f.bp * c[j].k;
                    switch (t) { case 0: x = f.lp; break; case 1: x = f.hp; break; case 2: x = bpn; break; case 3: x -= bpn; break; default: x += bpn * (4.0f * rs); break; }
                }
                b[i] = dsp::mix (clean, x, w);
            }
        }
    }
};

// The saturation sits inside the feedback loop, so the whole ladder runs at 2x (4x in a render)
struct Ladder : Fx
{
    LadderCore lad[3]; Ramp gR[3], kR, drv; OverPath over; DelayComp dry;
    Ladder()
    {
        add (P::choice ("type", "Type", { "LP 24", "LP 12", "BP", "HP" }, 0)); add (P::log ("cut", "Cutoff", 20, 20000, 2000, "Hz"));
        add (P::pct ("res", "Reso", 0.4f)); add (P::lin ("drive", "Drive", 0, 36, 6, "dB")); add (P::pct ("mix", "Mix", 1));
    }
    void clear() override { for (auto& x : lad) x.reset(); for (auto& x : gR) x.reset(); kR.reset(); drv.reset(); over.reset(); dry.reset(); }
    void init() override { over.prepare(); dry.setLength (over.lat); }
    int latency() const override { return over.lat; }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const int t = ch (0); const float kT = v (2) * 4.3f, dT = db (v (3)), hz = v (1); float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); dry.process (dl, dr, n);
        over.process (l, r, n, OverPath::automatic (ci.offline), [&] (int q, float* a, float* b, int N, int F)
        {
            Ramp kr = kR, d = drv; kr.to (kT, N); d.to (dT, N); gR[q].to (tanHz (hz, sr * F), N);
            for (int i = 0; i < N; ++i) { const float g = gR[q].next(), k = kr.next(), x = d.next(), og = 1.0f / std::sqrt (juce::jmax (1.0f, x)); a[i] = lad[q].tick (0, a[i] * x, g, k, t) * og; b[i] = lad[q].tick (1, b[i] * x, g, k, t) * og; }
        }, [&] (int from, int to) { lad[to] = lad[from]; gR[to].reset(); });
        kR.set (kT); drv.set (dT); wet.to (v (4), n); for (int i = 0; i < n; ++i) { const float w = wet.next(); l[i] = dsp::mix (dl[i], l[i], w); r[i] = dsp::mix (dr[i], r[i], w); }
    }
};

// Cytomic SVF equaliser band: coefficients glide per sample and stay stable under fast modulation
struct EqBand
{
    Ramp g, k, m0, m1, m2; SvfState s[2];
    void reset() { for (auto* x : { &g, &k, &m0, &m1, &m2 }) x->reset(); s[0].reset(); s[1].reset(); }
    void set (float G, float K, float a, float b, float c, int n) { g.to (G, n); k.to (K, n); m0.to (a, n); m1.to (b, n); m2.to (c, n); }
    void bell (float hz, float q, float gain, double sr, int n) { const float A = std::pow (10.0f, gain / 40.0f), K = 1.0f / (q * A); set (tanHz (hz, sr), K, 1, K * (A * A - 1), 0, n); }
    void shelf (bool high, float hz, float gain, double sr, int n)
    {
        const float A = std::pow (10.0f, gain / 40.0f), K = 1.41421356f, t = tanHz (hz, sr);
        if (high) set (t * std::sqrt (A), K, A * A, K * (1 - A) * A, 1 - A * A, n); else set (t / std::sqrt (A), K, 1, K * (A - 1), A * A - 1, n);
    }
    void run (float* l, float* r, int n)
    {
        SvfCoef c; for (int i = 0; i < n; ++i) { c.set (g.next(), k.next()); const float a = m0.next(), b = m1.next(), d = m2.next(); s[0].tick (c, l[i]); l[i] = a * l[i] + b * s[0].bp + d * s[0].lp; s[1].tick (c, r[i]); r[i] = a * r[i] + b * s[1].bp + d * s[1].lp; }
    }
};

struct Eq3 : Fx
{
    EqBand lo, mi, hi;
    Eq3()
    {
        add (P::lin ("lg", "Low", -24, 24, 0, "dB")); add (P::lin ("mg", "Mid", -24, 24, 0, "dB")); add (P::lin ("hg", "High", -24, 24, 0, "dB"));
        add (P::log ("lf", "Low Freq", 30, 800, 120, "Hz")); add (P::log ("mf", "Mid Freq", 100, 10000, 1000, "Hz")); add (P::log ("hf", "High Freq", 1000, 18000, 6000, "Hz")); add (P::log ("mq", "Mid Q", 0.2f, 12, 0.8f));
    }
    void clear() override { lo.reset(); mi.reset(); hi.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override { lo.shelf (false, v (3), v (0), sr, n); mi.bell (v (4), v (6), v (1), sr, n); hi.shelf (true, v (5), v (2), sr, n); lo.run (l, r, n); mi.run (l, r, n); hi.run (l, r, n); }
};

struct Formant : Fx
{
    FormantCore<4> f;
    Formant() { add (P::pct ("vowel", "Vowel", 0)); add (P::lin ("shift", "Shift", -12, 12, 0, "st")); add (P::pct ("sharp", "Sharp", 0.5f)); add (P::pct ("mix", "Mix", 1)); }
    void clear() override { f.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        f.to (v (0), v (1), 3.0f + 17.0f * v (2), sr, n); wet.to (v (3), n);
        for (int i = 0; i < n; ++i) { f.next(); const float w = wet.next(); l[i] = dsp::mix (l[i], f.tick (0, l[i]), w); r[i] = dsp::mix (r[i], f.tick (1, r[i]), w); }
    }
};

// Second-order all-passes in series: magnitude stays, phase (group delay) spreads around Freq
struct Disperser : Fx
{
    static constexpr int maxStages = 32; SvfCoef c; SvfState s[2][maxStages]; float cur = -1, lf = 0;
    Disperser() { add (P::log ("freq", "Freq", 20, 18000, 150, "Hz")); add (P::lin ("amt", "Stages", 4, 32, 12)); add (P::log ("pinch", "Pinch", 0.2f, 12, 1)); add (P::pct ("mix", "Mix", 1)); }
    void clear() override { c.reset(); for (auto& k : s) for (auto& x : k) x.reset(); cur = -1; lf = 0; }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        // The number of stages rests on an integer; while it changes the last stage blends in slowly
        const float target = std::round (v (1)), inc = 1.0f / (0.004f * (float) sr); if (cur < 0) cur = target; const float want = std::log (v (0)); if (lf == 0) lf = want; lf += (want - lf) * (1 - std::exp (-(float) n / (0.02f * (float) sr))); /* 20 ms: the energy stored in 32 stages must not burst */ c.to (std::exp (lf), v (2), sr, n); wet.to (v (3), n);
        for (int i = 0; i < n; ++i)
        {
            c.next(); const float w = wet.next(); if (cur < target) cur = juce::jmin (target, cur + inc); else if (cur > target) cur = juce::jmax (target, cur - inc); const int full = (int) cur; const float fr = cur - (float) full;
            for (int k = 0; k < 2; ++k)
            {
                float* b = k ? r : l; float x = b[i]; auto* a = s[k]; for (int j = 0; j < full; ++j) { a[j].tick (c, x); x -= 2 * c.k * a[j].bp; }
                if (fr > 0 && full < maxStages) { a[full].tick (c, x); x -= 2 * c.k * a[full].bp * fr; } b[i] = dsp::mix (b[i], x, w);
            }
        }
    }
};
} // namespace

Module* makeFilter()    { return new Filter(); }
Fx* makeLadder26()      { return new Ladder(); }
Module* makeEq3()       { return new Eq3(); }
Fx* makeFormant26()     { return new Formant(); }
Module* makeDisperser() { return new Disperser(); }
