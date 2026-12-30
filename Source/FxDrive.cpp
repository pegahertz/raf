#include "Loudness.h"
#include "FxBase.h"

using namespace dsp;

namespace
{
// One-pole tilt: lows fall while highs rise (or the other way round); leaves the signal alone at 0 dB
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
    enum { type, drive, bias, stages, bits, rate, pre, post, tone, quality, out, mixp, autoG }; enum { fold = 3, rectify = 5, tape = 7, crush = 8 };
    struct Path { OnePole loss[2]; float held[2] {}, hp = 1; };      // each quality path has its own state
    OverPath over; Path path[3]; DelayComp dry; Tilt t0, t1; OnePole tn[2], dc[2]; Ramp drv, bi, outG, tw, agR; AutoGain ag;
    Drive()
    {
        add (P::choice ("type", "Type", { "Tube", "Soft", "Hard", "Fold", "Sine", "Rectify", "Fuzz", "Tape", "Crush" }, 0)); add (P::lin ("drive", "Drive", 0, 48, 12, "dB"));
        add (P::bip ("bias", "Bias", 0)); add (P::choice ("stg", "Stages", { "1", "2", "3" }, 0));
        add (P::lin ("bits", "Bits", 1, 16, 8).cond ("type", crush)); add (P::log ("rate", "Rate", 200, 48000, 12000, "Hz").cond ("type", crush));
        add (P::lin ("pre", "Pre Tilt", -12, 12, 0, "dB")); add (P::lin ("post", "Post Tilt", -12, 12, 0, "dB"));
        add (P::log ("tone", "Tone", 400, 20000, 20000, "Hz")); { auto q = P::choice ("os", "Quality", { "1x", "2x", "4x", "Auto 2x", "Auto 1x" }, 3); q.choiceHints = { "1x", "2x", "4x", "Auto (2x / 4x Off)", "Auto (1x / 4x Off)" }; add (q); } add (P::lin ("out", "Output", -36, 12, -3, "dB")); add (P::pct ("mix", "Mix", 1)); add (P::toggle ("ag", "Auto Gain", false));
    }
    void init() override { over.prepare(); mirror.prepare(); dry.setLength (over.lat); ag.prepare (sr); }
    // Delta: the clean sound goes through the same up/downsampling and DC filter; at neutral settings the difference is zero
    OverPath mirror; OnePole rdc[2]; float dcHz() const override { return v (mixp) >= 1 ? 8.0f : 0.0f; }
    void clearReference() override { mirror.reset(); rdc[0] = dc[0]; rdc[1] = dc[1]; }
    void reference (const float* l, const float* r, float* dl, float* dr, int n, const ChunkInfo& ci) override
    {
        float a[kChunk], b[kChunk]; std::copy (l, l + n, a); std::copy (r, r + n, b); mirror.process (a, b, n, OverPath::choice (ch (quality), ci.offline), [] (int, float*, float*, int, int) {}, [] (int, int) {});
        Ramp w = wet; w.to (v (mixp), n); for (auto& x : rdc) x.setHz (8, sr); for (int i = 0; i < n; ++i) { const float k = w.next(); dl[i] = dsp::mix (dl[i], rdc[0].hp (a[i]), k); dr[i] = dsp::mix (dr[i], rdc[1].hp (b[i]), k); }
    }
    void clear() override
    {
        over.reset(); for (auto& p : path) p = {}; dry.reset(); t0.reset(); t1.reset(); for (int c = 0; c < 2; ++c) { tn[c].reset(); dc[c].reset(); }
        for (auto* x : { &drv, &bi, &outG, &tw, &agR }) x->reset(); ag.reset();
    }
    int latency() const override { return over.lat; }

    static float shape (int t, float x)
    {
        switch (t)
        {
            case 0: return x >= 0 ? 1 - std::exp (-x) : -std::tanh (-x * 0.8f) * 0.9f;
            case 1: return std::tanh (x);
            case 2: return juce::jlimit (-1.0f, 1.0f, x);
            case fold: { float p = (x + 1) * 0.25f; p -= std::floor (p); return p < 0.5f ? 4 * p - 1 : 3 - 4 * p; }
            case 4: return std::sin (x * 1.5708f);
            case rectify: return std::tanh (std::abs (x)) * 1.6f - 0.8f;
            case tape: { const float y = 3 * x, a = std::abs (y); return a < 0.05f ? x : (1.0f / std::tanh (y) - 1.0f / y); }     // Langevin: magnetic saturation curve
            case crush: return juce::jlimit (-1.0f, 1.0f, x);
            default: { const float s = x / (1 + std::abs (x)); return juce::jlimit (-1.0f, 1.0f, 2.2f * s - 0.6f * s * s * s); }
        }
    }

    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); dry.process (dl, dr, n);
        const int t = ch (type), S = ch (stages) + 1; t0.run (l, r, n, v (pre), sr); const float gT = std::pow (10.0f, v (drive) / (float) S * 0.05f), bT = v (bias), lv = std::pow (2.0f, v (bits) - 1.0f);
        over.process (l, r, n, OverPath::choice (ch (quality), ci.offline), [&] (int q, float* a, float* b2, int N, int F)
        {
        auto& [loss, held, hp] = path[q]; float* u[2] { a, b2 }; Ramp gr = drv, br = bi; gr.to (gT, N); br.to (bT, N);
        const float inc = juce::jmin (1.0f, v (rate) / (float) (sr * F)); if (t == tape) for (auto& x : loss) x.setHz (15000.0f - 200.0f * v (drive), sr * F);
        for (int i = 0; i < N; ++i)
        {
            const float d = gr.next(), b = br.next(); bool take = true; if (t == crush) { hp += inc; take = hp >= 1; if (take) hp -= std::floor (hp); }
            for (int c = 0; c < 2; ++c)
            {
                float x = u[c][i]; for (int s = 0; s < S; ++s) { const float bb = (s & 1) ? -b : b; x = shape (t, x * d + bb) - (t == rectify ? 0.0f : shape (t, bb)); }
                if (t == tape) x = loss[c].lp (x); else if (t == crush) { if (take) held[c] = std::round (x * lv) / lv; x = held[c]; }
                u[c][i] = x;
            }
        }
        }, [&] (int from, int to) { path[to] = path[from]; });
        drv.set (gT); bi.set (bT); t1.run (l, r, n, v (post), sr);
        outG.to (db (v (out)), n); wet.to (v (mixp), n); for (int c = 0; c < 2; ++c) { tn[c].setHz (v (tone), sr); dc[c].setHz (8, sr); } tw.to (juce::jlimit (0.0f, 1.0f, (20000.0f - v (tone)) / 2000.0f), n);
        for (int i = 0; i < n; ++i) { const float k = tw.next(), a = dc[0].hp (l[i]), b = dc[1].hp (r[i]), ta = tn[0].lp (a), tb = tn[1].lp (b); l[i] = dsp::mix (a, ta, k); r[i] = dsp::mix (b, tb, k); }
        agR.to (ag.update (dl, dr, l, r, n, on (autoG), 1.4125375f), n);      // Output defaults to -3 dB: with Auto Gain on that position means "same level as the input", and Output becomes a fine trim on top
        for (int i = 0; i < n; ++i) { const float g = outG.next() * agR.next(), w = wet.next(); l[i] = dsp::mix (dl[i], l[i] * g, w); r[i] = dsp::mix (dr[i], r[i] * g, w); }
        if (! on (autoG) && ag.gain() == 1.0f) agR.set (1);
    }
};
} // namespace

Module* makeDrive() { return new Drive(); }
