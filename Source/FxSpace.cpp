#include "Fx27.h"

using namespace dsp;

namespace
{
// Ducks the wet sound while there is input
struct Ducker
{
    float env = 0, ea = 0, er = 0;
    void set (double sr) { ea = timeCoef (5, sr); er = timeCoef (180, sr); }
    float tick (float l, float r, float depth) { const float x = juce::jmax (std::abs (l), std::abs (r)); env += (x - env) * (x > env ? ea : er); return 1.0f / (1.0f + depth * 4 * env); }
};

struct Delay : Fx
{
    enum { sync, time, div, offset, fb, mode, rev, glide, lowcut, highcut, wobble, duck, mixp, since27 }; enum { stereo, pingpong, tape };
    DelayLine d[2]; OnePole lc[2], hc[2], tl[2]; float cur[2] { -1, -1 }, ph[2] {}, rp[2] {}, rv = 0; Ducker dk; Ramp fbR, md, dkR;
    Delay()
    {
        add (P::toggle ("sync", "Sync", true)); add (P::log ("time", "Time", 1, 2000, 300, "ms").cond ("sync", 0).twin ("div")); add (P::div ("div", "Time", 10).cond ("sync", 1).twin ("time")); add (P::lin ("ofs", "R Offset", -0.5f, 0.5f, 0, "%"));
        add (P::lin ("fb", "Feedback", 0, 1.1f, 0.4f, "%")); add (P::choice ("mode", "Mode", { "Stereo", "Ping-Pong", "Tape" }, 0)); add (P::toggle ("rev", "Reverse", false)); add (P::log ("glide", "Glide", 5, 2000, 80, "ms"));
        add (P::log ("lc", "Low Cut", 20, 2000, 80, "Hz")); add (P::log ("hc", "High Cut", 500, 20000, 8000, "Hz")); add (P::pct ("mod", "Wobble", 0)); add (P::pct ("duck", "Duck", 0)); add (P::pct ("mix", "Mix", 0.35f)); add (P::toggle ("v27", "2.7 Engine", true).fixed().hide());
    }
    void init() override { for (auto& x : d) x.prepare ((int) (8 * sr)); dk.set (sr); for (auto& x : tl) x.setHz (6500, sr); }
    void clear() override { for (int c = 0; c < 2; ++c) { d[c].reset(); lc[c].reset(); hc[c].reset(); tl[c].reset(); cur[c] = -1; ph[c] = rp[c] = 0; } rv = on (rev) ? 1.0f : 0.0f; dk.env = 0; fbR.reset(); md.reset(); dkR.reset(); }

    // Reverse read: two heads half a turn apart, with windows that always sum to 1
    float backwards (int c, float len) const
    {
        const float a = rp[c], b = a < 0.5f ? a + 0.5f : a - 0.5f, w = hann (a); return d[c].cubic (1 + 2 * a * len) * w + d[c].cubic (1 + 2 * b * len) * (1 - w);
    }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const float maxD = (float) d[0].size() * 0.49f, T = on (sync) ? (float) (SyncDiv::beats (ch (div)) * ci.samplesPerBeat()) : v (time) * 0.001f * (float) sr; const float tg[2] { juce::jlimit (1.0f, maxD, T), juce::jlimit (1.0f, maxD, T * (1 + v (offset))) };
        if (on (since27)) { fx27::delay ({ d, lc, hc, tl, cur, ph, rp, &rv, dk.env, dk.ea, dk.er, fbR, md, dkR }, { { tg[0], tg[1] }, ch (mode), on (rev), v (fb), v (glide), v (lowcut), v (highcut), v (wobble), v (duck) }, { sr, wet, v (mixp) }, l, r, n); return; }
        for (int c = 0; c < 2; ++c) { if (cur[c] < 0) cur[c] = tg[c]; lc[c].setHz (v (lowcut), sr); hc[c].setHz (v (highcut), sr); }
        const int m = ch (mode); const float gl = timeCoef (v (glide), sr), rt = on (rev) ? 1.0f : 0.0f, rs = 1.0f / (0.012f * (float) sr); fbR.to (v (fb), n); wet.to (v (mixp), n); dkR.to (v (duck), n); md.to ((v (wobble) + (m == tape ? 0.12f : 0.0f)) * 0.004f * (float) sr, n);
        for (int i = 0; i < n; ++i)
        {
            ph[0] += 0.7f / (float) sr; ph[0] -= std::floor (ph[0]); ph[1] += 6.1f / (float) sr; ph[1] -= std::floor (ph[1]); rv = juce::jlimit (0.0f, 1.0f, rv + (rt > rv ? rs : rt < rv ? -rs : 0.0f));
            const float wob = md.next() * (1 + std::sin (twoPi * ph[0]) + (m == tape ? 0.12f * std::sin (twoPi * ph[1]) : 0.0f)), g = fbR.next(), w = wet.next(), du = dk.tick (l[i], r[i], dkR.next()); float a[2], f[2];
            for (int c = 0; c < 2; ++c)
            {
                cur[c] += (tg[c] - cur[c]) * gl; rp[c] += 1.0f / juce::jmax (64.0f, cur[c]); if (rp[c] >= 1) rp[c] -= 1;
                a[c] = rv < 1 ? d[c].cubic (juce::jmax (1.0f, cur[c] + wob)) : 0.0f; if (rv > 0) a[c] = dsp::mix (a[c], backwards (c, juce::jmax (64.0f, cur[c])), rv);
                f[c] = hc[c].lp (lc[c].hp (a[c])); if (m == tape) f[c] = tl[c].lp (softClip (f[c] * 1.6f) / 1.45f); f[c] *= g;
            }
            if (m == pingpong) { d[0].push (softClip (0.5f * (l[i] + r[i]) + f[1])); d[1].push (softClip (f[0])); } else { d[0].push (softClip (l[i] + f[0])); d[1].push (softClip (r[i] + f[1])); }
            l[i] = dsp::mix (l[i], a[0] * du, w); r[i] = dsp::mix (r[i], a[1] * du, w);
        }
    }
};

// 8-line feedback delay network: Hadamard matrix (energy preserving), slow delay modulation per line
struct Reverb : Fx
{
    enum { size, decay, predelay, damp, lowcut, highcut, mod, width, duck, freeze, mixp };
    static constexpr int N = 8; DelayLine d[N], pre[2]; AllpassDelay ap[2][4]; OnePole lp[N], hp[2], hc[2]; float ph = 0, held = -1; Ramp len[N], pd, inG, wd, dkR; Ducker dk;
    Reverb()
    {
        add (P::pct ("size", "Size", 0.6f)); add (P::log ("decay", "Decay", 100, 30000, 2500, "ms")); add (P::lin ("pre", "Pre", 0, 250, 10, "ms")); add (P::log ("damp", "Damp", 500, 20000, 7000, "Hz"));
        add (P::log ("lc", "Low Cut", 20, 1000, 120, "Hz")); add (P::log ("hc", "High Cut", 1000, 20000, 20000, "Hz")); add (P::pct ("mod", "Mod", 0.3f)); add (P::pct ("width", "Width", 1)); add (P::pct ("duck", "Duck", 0)); add (P::toggle ("frz", "Freeze", false)); add (P::pct ("mix", "Mix", 0.3f));
    }
    void init() override
    {
        for (auto& x : d) x.prepare ((int) (0.2 * sr)); for (auto& x : pre) x.prepare ((int) (0.3 * sr)); dk.set (sr);
        static const float L[2][4] { { 4.77f, 3.59f, 12.73f, 9.31f }, { 5.03f, 3.83f, 12.21f, 9.71f } };
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 4; ++k) { auto& a = ap[c][k]; a.len = (int) (L[c][k] * 0.001 * sr); a.d.prepare (a.len + 4); a.g = k < 2 ? 0.7f : 0.6f; }
    }
    void clear() override
    {
        for (auto& x : d) x.reset(); for (auto& x : pre) x.reset(); for (auto& c : ap) for (auto& a : c) a.d.reset(); for (auto& x : lp) x.reset(); for (auto& x : hp) x.reset(); for (auto& x : hc) x.reset(); for (auto& x : len) x.reset();
        for (auto* x : { &pd, &inG, &wd, &dkR }) x->reset(); ph = 0; held = -1; dk.env = 0;
    }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const float T[N] { 31.7f, 37.1f, 41.3f, 47.9f, 53.3f, 61.1f, 67.7f, 73.9f };
        const bool frz = on (freeze); if (! frz || held < 0) held = 0.25f + 1.5f * v (size);     // Size stays fixed while frozen
        const float md = frz ? 0.0f : v (mod) * 0.0006f * (float) sr; pd.to (v (predelay) * 0.001f * (float) sr, n); wet.to (v (mixp), n); inG.to (frz ? 0.0f : 0.5f, n); wd.to (v (width), n); dkR.to (v (duck), n);
        ph += 0.45f * (float) n / (float) sr; ph -= std::floor (ph); float g[N];
        for (int k = 0; k < N; ++k)
        {
            const float base = T[k] * held * 0.001f * (float) sr; len[k].to (frz ? std::round (base) : base + md * (1 + std::sin (twoPi * (ph + (float) k * 0.125f))), n);
            g[k] = frz ? 0.99999f : std::pow (0.001f, T[k] * held / v (decay)); lp[k].setHz (v (damp), sr);
        }
        for (auto& h : hp) h.setHz (v (lowcut), sr); for (auto& h : hc) h.setHz (v (highcut), sr); const bool cutHigh = v (highcut) < 19900; constexpr float H = 0.35355339f;
        for (int i = 0; i < n; ++i)
        {
            pre[0].push (l[i]); pre[1].push (r[i]); const float P0 = pd.next(), w = wet.next(), ig = inG.next(), W = wd.next(), du = dk.tick (l[i], r[i], dkR.next()); float in[2], x[N], oL = 0, oR = 0;
            for (int c = 0; c < 2; ++c) { float y = hp[c].hp (pre[c].read (P0)) * ig; for (auto& a : ap[c]) y = a.tick (y); in[c] = y; }
            for (int k = 0; k < N; ++k)
            {
                const float t = len[k].next(), y = frz ? d[k].at ((int) (t + 0.5f)) : d[k].cubic (t); const float f = lp[k].lp (y); x[k] = (frz ? y : f) * g[k]; ((k & 1) ? oR : oL) += x[k] * ((k & 2) ? -1.0f : 1.0f);
            }
            for (int s = 1; s < N; s <<= 1) for (int a = 0; a < N; a += 2 * s) for (int b = a; b < a + s; ++b) { const float p = x[b], q = x[b + s]; x[b] = p + q; x[b + s] = p - q; }     // fast Walsh-Hadamard
            for (int k = 0; k < N; ++k) d[k].push (juce::jlimit (-8.0f, 8.0f, in[k & 1] + x[k] * H));
            float m = 0.45f * (oL + oR) * du, s = 0.45f * (oL - oR) * W * du, a = m + s, b = m - s; const float ha = hc[0].lp (a), hb = hc[1].lp (b); if (cutHigh) { a = ha; b = hb; }
            l[i] = dsp::mix (l[i], a, w); r[i] = dsp::mix (r[i], b, w);
        }
    }
};
} // namespace

Module* makeDelay()  { return new Delay(); }
Fx* makeReverb26()   { return new Reverb(); }
