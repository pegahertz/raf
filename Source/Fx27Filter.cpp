#include "Fx27.h"

using namespace dsp;

namespace
{
//============================================================================== LADDER
// Four transistor-ladder poles, each with its own tanh: 4-pole zero-delay feedback where every stage saturates, not only the feedback path.
// tanh (x) is written as x * bend (x). With the bends of the last known voltages the loop is linear and solved exactly; a second pass repeats it with the voltages just found
struct LadderCore
{
    float s[2][4] {}, y[2][5] {};
    void reset() { *this = LadderCore(); }
    static float bend (float x) { const float a = x * x; if (a > 20.0f) return 1 / std::abs (x); return ((a + 105) * a + 945) / ((15 * a + 420) * a + 945); }
    float tick (int c, float x, float g, float k, int type)
    {
        auto* z = s[c]; auto* o = y[c]; float t0 = bend (x - k * o[4]), t1 = bend (o[1]), t2 = bend (o[2]), t3 = bend (o[3]), t4 = bend (o[4]), u = 0, v1 = 0, v2 = 0, v3 = 0, v4 = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            // Stage: v = z + g (tanh (before) - tanh (v))   ->   v = (z + g t(before) before) / (1 + g t)
            const float d1 = 1 / (1 + g * t1), d2 = 1 / (1 + g * t2), d3 = 1 / (1 + g * t3), d4 = 1 / (1 + g * t4), a1 = g * t0 * d1, a2 = g * t1 * d2, a3 = g * t2 * d3, a4 = g * t3 * d4;
            const float rest = d4 * z[3] + a4 * (d3 * z[2] + a3 * (d2 * z[1] + a2 * d1 * z[0])), all = a1 * a2 * a3 * a4;
            v4 = (rest + all * x) / (1 + k * all); u = x - k * v4; v1 = d1 * z[0] + a1 * u; v2 = d2 * z[1] + a2 * v1; v3 = d3 * z[2] + a3 * v2; v4 = d4 * z[3] + a4 * v3;
            if (pass == 0) { t0 = bend (u); t1 = bend (v1); t2 = bend (v2); t3 = bend (v3); t4 = bend (v4); }
        }
        z[0] = 2 * v1 - z[0]; z[1] = 2 * v2 - z[1]; z[2] = 2 * v3 - z[2]; z[3] = 2 * v4 - z[3]; o[1] = v1; o[2] = v2; o[3] = v3; o[4] = v4;
        // HP: every term as the currents see it, through its tanh. Then the five cancel exactly at 0 Hz, however hard the stages are driven
        switch (type) { case 0: return v4; case 1: return v2; case 2: return 4 * (v2 - 2 * v3 + v4); default: return u * t0 - 4 * (v1 * t1) + 6 * (v2 * t2) - 4 * (v3 * t3) + v4 * t4; }
    }
};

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
            for (int i = 0; i < N; ++i) { const float g = gR[q].next(), k = kr.next(), x = d.next(), up = x * (1 + 0.5f * k), og = 1.0f / std::sqrt (juce::jmax (1.0f, x)); a[i] = lad[q].tick (0, a[i] * up, g, k, t) * og; b[i] = lad[q].tick (1, b[i] * up, g, k, t) * og; }
        }, [&] (int from, int to) { lad[to] = lad[from]; gR[to].reset(); });
        kR.set (kT); drv.set (dT); wet.to (v (4), n); for (int i = 0; i < n; ++i) { const float w = wet.next(); l[i] = dsp::mix (dl[i], l[i], w); r[i] = dsp::mix (dr[i], r[i], w); }
    }
};

//============================================================================== FORMANT
// Formants of A E I O U (Hz) and their gains, as before
const float vowF[5][4] { { 730, 1090, 2440, 3400 }, { 530, 1840, 2480, 3500 }, { 270, 2290, 3010, 3700 }, { 570, 840, 2410, 3300 }, { 300, 870, 2240, 3200 } };
const float vowA[5][4] { { 1, 0.5f, 0.2f, 0.1f }, { 1, 0.45f, 0.3f, 0.12f }, { 1, 0.35f, 0.3f, 0.15f }, { 1, 0.5f, 0.1f, 0.06f }, { 1, 0.3f, 0.08f, 0.05f } };

// Signs alternate (+ - + -). A band-pass turns the phase by +90 degrees below its peak and by -90 above: with equal signs two neighbours cancel somewhere between them,
// a hole that no throat has. The width in Hz grows only slowly from F1 to F4, as measured in voices, so the upper formants are the sharper filters
struct Formant : Fx
{
    static constexpr int N = 4; static constexpr float sign[N] { 1, -1, 1, -1 }, sharp[N] { 0.85f, 1.15f, 1.5f, 1.6f };
    SvfCoef c[N]; SvfState s[2][N]; Ramp amp[N];
    Formant() { add (P::pct ("vowel", "Vowel", 0)); add (P::lin ("shift", "Shift", -12, 12, 0, "st")); add (P::pct ("sharp", "Sharp", 0.5f)); add (P::pct ("mix", "Mix", 1)); }
    void clear() override { for (auto& x : c) x.reset(); for (auto& k : s) for (auto& x : k) x.reset(); for (auto& x : amp) x.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float p = v (0) * 4.0f, q = 3.0f + 17.0f * v (2), sh = std::pow (2.0f, v (1) / 12.0f); const int i0 = juce::jlimit (0, 3, (int) p); const float t = p - (float) i0; wet.to (v (3), n);
        for (int k = 0; k < N; ++k) { c[k].to (vowF[i0][k] * std::pow (vowF[i0 + 1][k] / vowF[i0][k], t) * sh, q * sharp[k], sr, n); amp[k].to (dsp::mix (vowA[i0][k], vowA[i0 + 1][k], t) * 2.2f * sign[k], n); }
        for (int i = 0; i < n; ++i)
        {
            float a = 0, b = 0; for (int k = 0; k < N; ++k) { c[k].next(); const float g = amp[k].next() * c[k].k; s[0][k].tick (c[k], l[i]); s[1][k].tick (c[k], r[i]); a += s[0][k].bp * g; b += s[1][k].bp * g; }
            const float w = wet.next(); l[i] = dsp::mix (l[i], a, w); r[i] = dsp::mix (r[i], b, w);
        }
    }
};
} // namespace

Module* makeLadder()  { return new TwoEngines (makeLadder26(), new Ladder()); }
Module* makeFormant() { return new TwoEngines (makeFormant26(), new Formant()); }
