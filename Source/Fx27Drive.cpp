#include "Fx27.h"
#include "Loudness.h"

using namespace dsp;

//============================================================================== two engines, one set of knobs
TwoEngines::TwoEngines (Fx* before27, Fx* since27, bool ownLatency) : past (before27), now (since27), latent (ownLatency)
{
    // The settings are shared objects: the new engine lists them all, the old one uses the first ones under the same ids
    for (auto* p : now->params) params.add (p);
    for (int i = 0; i < past->params.size(); ++i) { jassert (past->params[i]->def.id == params[i]->def.id); past->params.set (i, params[i].get()); }
    gate = add (P::toggle ("v27", "2.7 Engine", true).fixed().hide());
}
void TwoEngines::clear() { isNew = wantsNew(); past->reset(); now->reset(); }

// Audio thread. An engine with its own latency takes over only together with the graph that was built for it
Fx& TwoEngines::pick()
{
    const bool want = latent ? hasConfig : on (gate); if (want != isNew) { isNew = want; used().reset(); } return used();
}

//============================================================================== DRIVE
namespace
{
enum Curve { tube, soft, hard, fold, sine, rectify, fuzz, tape, crush, triode, transformer, diode };

double lnCosh (double x) { const double a = std::abs (x); return a > 18 ? a - 0.69314718055994531 : a + std::log1p (std::exp (-2 * a)) - 0.69314718055994531; }
constexpr double halfPi = 1.5707963267948966;

// Fuzz: 2.2 s - 0.6 s^3 with s = x / (1 + |x|), flat from the point where it reaches 1
double fuzzArea (double a) { const double t = 1 + a, ln = std::log (t); return 2.2 * (a - ln) - 0.6 * (t - 3 * ln - 3 / t + 0.5 / (t * t) + 1.5); }
struct FuzzEdge { double at, area; FuzzEdge() { double s = 0.5; for (int i = 0; i < 20; ++i) s -= (2.2 * s - 0.6 * s * s * s - 1) / (2.2 - 1.8 * s * s); at = s / (1 - s); area = fuzzArea (at); } };
const FuzzEdge fuzzEdge;

// Triode: tanh around the point where its third-order term vanishes, so quiet and medium levels gain an octave (2nd harmonic) and almost nothing else
constexpr double triodeK = 1.5, triodeT = 0.57735026918962576, triodeQ = 0.65847894846240835, triodeN = triodeK * (1 - triodeT * triodeT);
// Diode: one diode against two in series
constexpr double diodeUp = 0.3, diodeDown = 0.6;

double curve (int t, double x)
{
    switch (t)
    {
        case tube:        return x >= 0 ? 1 - std::exp (-x) : 0.9 * std::tanh (x / 0.9);      // slope 1 on both sides of zero: no kink
        case soft:        return std::tanh (x);
        case hard:        return juce::jlimit (-1.0, 1.0, x);
        case fold:        { double p = (x + 1) * 0.25; p -= std::floor (p); return p < 0.5 ? 4 * p - 1 : 3 - 4 * p; }
        case sine:        return std::sin (x * halfPi);
        case rectify:     return std::tanh (std::abs (x)) * 1.6 - 0.8;
        case tape:        { const double y = 3 * x; return std::abs (y) < 0.02 ? x : 1 / std::tanh (y) - 1 / y; }
        case triode:      return (std::tanh (triodeK * x + triodeQ) - triodeT) / triodeN;
        case transformer: return x / std::sqrt (1 + x * x);
        case diode:       return x >= 0 ? diodeUp * std::asinh (x / diodeUp) : diodeDown * std::asinh (x / diodeDown);
        default:          { const double s = x / (1 + std::abs (x)); return juce::jlimit (-1.0, 1.0, 2.2 * s - 0.6 * s * s * s); }
    }
}

// The exact integral of each curve
double area (int t, double x)
{
    switch (t)
    {
        case tube:        return x >= 0 ? x + std::exp (-x) - 1 : 0.81 * lnCosh (x / 0.9);
        case soft:        return lnCosh (x);
        case hard:        { const double a = std::abs (x); return a <= 1 ? 0.5 * x * x : a - 0.5; }
        case fold:        { double p = (x + 1) * 0.25; p -= std::floor (p); return p < 0.5 ? (8 * p - 4) * p : (12 - 8 * p) * p - 4; }
        case sine:        return -std::cos (x * halfPi) / halfPi;
        case rectify:     return std::copysign (1.6 * lnCosh (x), x) - 0.8 * x;
        case tape:        { const double y = 3 * std::abs (x); return y < 0.02 ? y * y / 18 : (y + std::log ((1 - std::exp (-2 * y)) / (2 * y))) / 3; }
        case triode:      return (lnCosh (triodeK * x + triodeQ) / triodeK - triodeT * x) / triodeN;
        case transformer: return std::sqrt (1 + x * x);
        case diode:       { const double A = x >= 0 ? diodeUp : diodeDown, z = x / A; return A * A * (z * std::asinh (z) - std::sqrt (z * z + 1) + 1); }
        default:          { const double a = std::abs (x); return a < fuzzEdge.at ? fuzzArea (a) : fuzzEdge.area + a - fuzzEdge.at; }
    }
}

// First-order antiderivative anti-aliasing: instead of the curve's value at a sample, its mean over the way from the last sample to this one. The way is taken in two halves,
// weighted 1/4 1/2 1/4: that puts a double zero on the strongest images. The means are a gentle low-pass; the pole after them gives the top octave back
struct Stage
{
    double x1 = 0, a1 = 0, h1 = 0, y1 = 0; int kind = -1;
    double tick (int t, double x, double p)
    {
        if (t != kind) { if (kind < 0) x1 = x; a1 = area (t, x1); kind = t; }
        const double m = 0.5 * (x + x1), am = area (t, m), a = area (t, x), d = m - x1; const bool flat = std::abs (d) < 1.0e-5;
        const double first = flat ? curve (t, 0.5 * (m + x1)) : (am - a1) / d, second = flat ? curve (t, 0.5 * (x + m)) : (a - am) / d, y = 0.25 * h1 + 0.5 * first + 0.25 * second;
        x1 = x; a1 = a; h1 = second; return y1 = (1 + p) * y - p * y1;
    }
    // The pole that lifts the treble again around 18 kHz, or below half the sample rate where that is lower (22.05 kHz projects at 1x)
    static double lift (double sr)
    {
        const double top = juce::jmin (18000.0, sr * 0.42), w = 4 * halfPi * top / sr, k = std::sin (w / 4) / (w / 4) * std::pow (std::cos (w / 4), 2), a = 1 - k * k, b = k * k - std::cos (w); return (b - std::sqrt (juce::jmax (0.0, b * b - a * a))) / a;
    }
};

// What a stage does to a sound that its curve leaves alone: the clean side of Delta passes the same means and the same pole
struct Straight
{
    double x1 = 0, h1 = 0, y1 = 0;
    double tick (double x, double p) { const double m = 0.5 * (x + x1), second = 0.5 * (x + m), y = 0.25 * h1 + 0.25 * (x1 + m) + 0.25 * second; x1 = x; h1 = second; return y1 = (1 + p) * y - p * y1; }
};

// Transformer: the core saturates with the lows, whose flux is larger. They are lifted before the curve and mostly put back after it
struct Core
{
    static constexpr float in = 2.0f, out = 1.2f; float a = 0.01f, z = 0, w = 0;
    void setHz (float hz, double sr) { a = 1.0f - std::exp (-twoPi * hz / (float) sr); }
    float lift (float x) { z += a * (x - z); return x + in * z; }
    float settle (float x) { const float y = (x - out * (1 - a) * w) / (1 + out * a); w += a * (y - w); return y; }
};

struct Tilt
{
    OnePole f[2]; Ramp lo, hi;
    void reset() { f[0].reset(); f[1].reset(); lo.reset(); hi.reset(); }
    void run (float* l, float* r, int n, float gainDb, double sr)
    {
        f[0].setHz (800, sr); f[1].a = f[0].a; hi.to (std::pow (10.0f, gainDb / 20.0f), n); lo.to (std::pow (10.0f, -gainDb / 20.0f), n);
        for (int i = 0; i < n; ++i) { const float a = lo.next(), b = hi.next(), x = f[0].lp (l[i]), y = f[1].lp (r[i]); l[i] = x * a + (l[i] - x) * b; r[i] = y * a + (r[i] - y) * b; }
    }
};

struct Drive : Fx
{
    enum { type, drive, bias, stages, bits, rate, pre, post, tone, quality, out, mixp, autoG, extra };
    struct Path      // each quality path has its own state
    {
        Stage st[2][3]; Core core[2]; OnePole loss[2]; float held[2] {}, hp = 1; int lastType = -1;
        void enter (int t) { if (t == lastType) return; lastType = t; for (int c = 0; c < 2; ++c) { core[c] = {}; loss[c].reset(); } }      // Tape and Transformer start empty, not with what they held the last time
    };
    OverPath over; Path path[3]; DelayComp dry; Tilt t0, t1; OnePole tn[2], dc[2]; Ramp drv, bi, outG, tw, agR; AutoGain ag; double lift[3] {};
    Drive()
    {
        // The three types of 2.7 sit behind their own switch: the nine older ones keep their 0..1 places in saves and automation
        add (P::choice ("type", "Type", { "Tube", "Soft", "Hard", "Fold", "Sine", "Rectify", "Fuzz", "Tape", "Crush" }, 0).alt ("type2", { "Triode (clean 2nd harmonic)", "Transformer (thick lows)", "Diode (asymmetric soft clip)" })); add (P::lin ("drive", "Drive", 0, 48, 12, "dB"));
        add (P::bip ("bias", "Bias", 0)); add (P::choice ("stg", "Stages", { "1", "2", "3" }, 0));
        add (P::lin ("bits", "Bits", 1, 16, 8).cond ("type", crush)); add (P::log ("rate", "Rate", 200, 48000, 12000, "Hz").cond ("type", crush));
        add (P::lin ("pre", "Pre Tilt", -12, 12, 0, "dB")); add (P::lin ("post", "Post Tilt", -12, 12, 0, "dB"));
        add (P::log ("tone", "Tone", 400, 20000, 20000, "Hz")); { auto q = P::choice ("os", "Quality", { "1x", "2x", "4x", "Auto 2x", "Auto 1x" }, 3); q.choiceHints = { "1x", "2x", "4x", "Auto (2x / 4x Off)", "Auto (1x / 4x Off)" }; add (q); }
        add (P::lin ("out", "Output", -36, 12, -3, "dB")); add (P::pct ("mix", "Mix", 1)); add (P::toggle ("ag", "Auto Gain", false));
        add (P::choice ("type2", "New Type", { "Off", "Triode", "Transformer", "Diode" }, 0).fixed().hide());
    }
    void init() override { for (int q = 0; q < 3; ++q) lift[q] = Stage::lift (sr * (1 << q)); over.prepare(); mirror.prepare(); dry.setLength (over.lat); ag.prepare (sr); }
    int latency() const override { return over.lat; }

    // Delta: the clean sound goes through the same up/downsampling and DC filter
    struct Plain { Straight st[2][3]; }; OverPath mirror; Plain plain[3]; OnePole rdc[2]; float dcHz() const override { return v (mixp) >= 1 ? 8.0f : 0.0f; }
    void clearReference() override { mirror.reset(); for (auto& p : plain) p = {}; rdc[0] = dc[0]; rdc[1] = dc[1]; }
    void reference (const float* l, const float* r, float* dl, float* dr, int n, const ChunkInfo& ci) override
    {
        float a[kChunk], b[kChunk]; std::copy (l, l + n, a); std::copy (r, r + n, b); const int S = ch (extra) == 0 && ch (type) == crush ? 0 : ch (stages) + 1;
        mirror.process (a, b, n, OverPath::choice (ch (quality), ci.offline), [&] (int q, float* x, float* y, int N, int) { float* u[2] { x, y }; for (int c = 0; c < 2; ++c) for (int s = 0; s < S; ++s) { auto& st = plain[q].st[c][s]; for (int i = 0; i < N; ++i) u[c][i] = (float) st.tick (u[c][i], lift[q]); } }, [&] (int from, int to) { plain[to] = plain[from]; });
        Ramp w = wet; w.to (v (mixp), n); for (auto& x : rdc) x.setHz (8, sr); for (int i = 0; i < n; ++i) { const float k = w.next(); dl[i] = dsp::mix (dl[i], rdc[0].hp (a[i]), k); dr[i] = dsp::mix (dr[i], rdc[1].hp (b[i]), k); }
    }
    void clear() override
    {
        over.reset(); for (auto& p : path) p = {}; dry.reset(); t0.reset(); t1.reset(); for (int c = 0; c < 2; ++c) { tn[c].reset(); dc[c].reset(); }
        for (auto* x : { &drv, &bi, &outG, &tw, &agR }) x->reset(); ag.reset();
    }

    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); dry.process (dl, dr, n);
        const int t = ch (extra) > 0 ? crush + ch (extra) : ch (type), S = ch (stages) + 1; t0.run (l, r, n, v (pre), sr);
        const float gT = std::pow (10.0f, v (drive) / (float) S * 0.05f), bT = v (bias), lv = std::pow (2.0f, v (bits) - 1.0f);
        over.process (l, r, n, OverPath::choice (ch (quality), ci.offline), [&] (int q, float* a, float* b2, int N, int F)
        {
            auto& p = path[q]; p.enter (t); float* u[2] { a, b2 }; Ramp gr = drv, br = bi; gr.to (gT, N); br.to (bT, N); const float inc = juce::jmin (1.0f, v (rate) / (float) (sr * F));
            if (t == tape) for (auto& x : p.loss) x.setHz (15000.0f - 200.0f * v (drive), sr * F); if (t == transformer) for (auto& x : p.core) x.setHz (110, sr * F);
            float seen = 0; double rest = 0;      // rest: what the curve gives at Bias alone
            for (int i = 0; i < N; ++i)
            {
                const float d = gr.next(), b = br.next(); bool take = true; if (t == crush) { p.hp += inc; take = p.hp >= 1; if (take) p.hp -= std::floor (p.hp); }
                if (! juce::exactlyEqual (b, seen)) { seen = b; rest = t == rectify ? 0.0 : curve (t, b); } const double other = S > 1 && b != 0 && t != rectify ? curve (t, -b) : 0.0;
                for (int c = 0; c < 2; ++c)
                {
                    if (t == crush) { float x = u[c][i]; for (int s = 0; s < S; ++s) { const float bb = (s & 1) ? -b : b; x = juce::jlimit (-1.0f, 1.0f, x * d + bb) - juce::jlimit (-1.0f, 1.0f, bb); } if (take) p.held[c] = std::round (x * lv) / lv; u[c][i] = p.held[c]; continue; }
                    float in = u[c][i]; if (t == transformer) in = p.core[c].lift (in); double x = in;
                    for (int s = 0; s < S; ++s) x = p.st[c][s].tick (t, x * d + ((s & 1) ? -b : b), lift[q]) - ((s & 1) ? other : rest);
                    float y = (float) x; if (t == tape) y = p.loss[c].lp (y); else if (t == transformer) y = p.core[c].settle (y); u[c][i] = y;
                }
            }
        }, [&] (int from, int to) { path[to] = path[from]; });
        drv.set (gT); bi.set (bT); t1.run (l, r, n, v (post), sr);
        outG.to (db (v (out)), n); wet.to (v (mixp), n); for (int c = 0; c < 2; ++c) { tn[c].setHz (v (tone), sr); dc[c].setHz (8, sr); } tw.to (juce::jlimit (0.0f, 1.0f, (20000.0f - v (tone)) / 2000.0f), n);
        for (int i = 0; i < n; ++i) { const float k = tw.next(), a = dc[0].hp (l[i]), b = dc[1].hp (r[i]), ta = tn[0].lp (a), tb = tn[1].lp (b); l[i] = dsp::mix (a, ta, k); r[i] = dsp::mix (b, tb, k); }
        agR.to (ag.update (dl, dr, l, r, n, on (autoG), 1.4125375f), n);
        for (int i = 0; i < n; ++i) { const float g = outG.next() * agR.next(), w = wet.next(); l[i] = dsp::mix (dl[i], l[i] * g, w); r[i] = dsp::mix (dr[i], r[i] * g, w); }
        if (! on (autoG) && ag.gain() == 1.0f) agR.set (1);
    }
};
} // namespace

Module* makeDrive() { return new TwoEngines (makeDrive26(), new Drive()); }
