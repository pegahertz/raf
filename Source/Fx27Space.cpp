#include "Fx27.h"

using namespace dsp;

//============================================================================== DELAY
// As in the Delay of FxSpace.cpp, but Wobble swings around the set time instead of adding to it: the echoes stay on the beat on average
void fx27::delay (const DelayState& s, const DelayKnobs& k, const Settings& set, float* l, float* r, int n)
{
    enum { stereo, pingpong, tape }; auto* d = s.d; const double sr = set.sr; const bool isTape = k.mode == tape; auto& wet = set.wet;
    for (int c = 0; c < 2; ++c) { if (s.cur[c] < 0) s.cur[c] = k.target[c]; s.lc[c].setHz (k.lowCut, sr); s.hc[c].setHz (k.highCut, sr); }
    const float gl = timeCoef (k.glideMs, sr), rt = k.reverse ? 1.0f : 0.0f, step = 1.0f / (0.012f * (float) sr); s.fb.to (k.feedback, n); wet.to (set.mix, n); s.duck.to (k.duck, n); s.mod.to ((k.wobble + (isTape ? 0.12f : 0.0f)) * 0.004f * (float) sr, n);
    auto backwards = [&] (int c, float len) { const float a = s.rp[c], b = a < 0.5f ? a + 0.5f : a - 0.5f, w = hann (a); return d[c].cubic (1 + 2 * a * len) * w + d[c].cubic (1 + 2 * b * len) * (1 - w); };
    for (int i = 0; i < n; ++i)
    {
        auto turn = [&] (float& p, float hz) { p += hz / (float) sr; p -= std::floor (p); return std::sin (twoPi * p); }; const float slow = turn (s.ph[0], 0.7f), quick = turn (s.ph[1], 6.1f); *s.rv = juce::jlimit (0.0f, 1.0f, *s.rv + (rt > *s.rv ? step : rt < *s.rv ? -step : 0.0f));
        const float m = s.mod.next(), sway = slow + (isTape ? 0.12f * quick : 0.0f), g = s.fb.next(), w = wet.next(), in = juce::jmax (std::abs (l[i]), std::abs (r[i])); s.duckEnv += (in - s.duckEnv) * (in > s.duckEnv ? s.duckA : s.duckR); const float du = 1.0f / (1.0f + s.duck.next() * 4 * s.duckEnv); float a[2], f[2];
        for (int c = 0; c < 2; ++c)
        {
            float& t = s.cur[c]; t += (k.target[c] - t) * gl; s.rp[c] += 1.0f / juce::jmax (64.0f, t); if (s.rp[c] >= 1) s.rp[c] -= 1;
            const float deep = juce::jmin (m, juce::jmax (0.0f, (t - 1) / 1.12f));      // a very short time leaves no room for the full swing
            a[c] = *s.rv < 1 ? d[c].cubic (juce::jmax (1.0f, t + deep * sway)) : 0.0f; if (*s.rv > 0) a[c] = dsp::mix (a[c], backwards (c, juce::jmax (64.0f, t)), *s.rv);
            f[c] = s.hc[c].lp (s.lc[c].hp (a[c])); if (isTape) f[c] = s.tl[c].lp (softClip (f[c] * 1.6f) / 1.45f); f[c] *= g;
        }
        if (k.mode == pingpong) { d[0].push (softClip (0.5f * (l[i] + r[i]) + f[1])); d[1].push (softClip (f[0])); } else { d[0].push (softClip (l[i] + f[0])); d[1].push (softClip (r[i] + f[1])); }
        l[i] = dsp::mix (l[i], a[0] * du, w); r[i] = dsp::mix (r[i], a[1] * du, w);
    }
}

namespace
{
//============================================================================== REVERB
// Up one octave without latency: two heads run through the last 60 ms at double speed, half a turn apart, under windows that add up to 1
struct OctaveUp
{
    DelayLine d; float ph = 0, step = 0, len = 0; SvfCoef lo, hi; SvfState a, b;
    void prepare (double sr) { len = (float) (0.060 * sr); d.prepare ((int) len + 8); step = 1 / len; lo.set (tanHz (250, sr), 1.414f); hi.set (tanHz (juce::jmin (6000.0f, (float) sr * 0.2f), sr), 1.414f); reset(); }
    void reset() { d.reset(); a.reset(); b.reset(); ph = 0; }
    float tick (float x)
    {
        a.tick (lo, x); b.tick (hi, a.hp); d.push (b.lp); ph += step; if (ph >= 1) ph -= 1; const float q = ph < 0.5f ? ph + 0.5f : ph - 0.5f, w = hann (ph); return d.cubic (1 + (1 - ph) * len) * w + d.cubic (1 + (1 - q) * len) * (1 - w);
    }
};

// 8-line feedback delay network (Hadamard) as before. New: every line sways at its own rate, none a simple ratio of another, so a long tail never repeats its chorus;
// early reflections that grow with Size; Freeze crosses over; four characters
struct Reverb : Fx
{
    enum { size, decay, predelay, damp, lowcut, highcut, mod, width, duck, freeze, mixp, mode }; enum { hall, plate, room, shimmer };
    static constexpr int N = 8, E = 8;
    struct Kind { float scale, bright, early, earlyTime, tail, dense, up; };
    static const Kind& kind (int m) { static const Kind k[4] { { 1.0f, 1.0f, 0.30f, 0.60f, 1.0f, 0, 0 }, { 0.62f, 1.9f, 0, 0.3f, 1.0f, 1, 0 }, { 0.36f, 0.85f, 0.85f, 0.25f, 0.8f, 0.4f, 0 }, { 1.0f, 1.1f, 0.15f, 0.60f, 1.0f, 0, 0.14f } }; return k[juce::jlimit (0, 3, m)]; }

    DelayLine d[N], pre[2]; AllpassDelay ap[2][6]; OnePole lp[N], hp[2], hc[2], er[2]; OctaveUp oct[2]; Ramp len[N], old[N], pd, inG, wd, dkR, early, tail, dense, up, erT, fz; float ph[N] {}, held = -1, frost = 0, env = 0, ea = 0, eR = 0, cross = 1; int cur = 0, from = 0; bool solid = false;

    Reverb()
    {
        add (P::pct ("size", "Size", 0.6f)); add (P::log ("decay", "Decay", 100, 30000, 2500, "ms")); add (P::lin ("pre", "Pre", 0, 250, 10, "ms")); add (P::log ("damp", "Damp", 500, 20000, 7000, "Hz"));
        add (P::log ("lc", "Low Cut", 20, 1000, 120, "Hz")); add (P::log ("hc", "High Cut", 1000, 20000, 20000, "Hz")); add (P::pct ("mod", "Mod", 0.3f)); add (P::pct ("width", "Width", 1)); add (P::pct ("duck", "Duck", 0)); add (P::toggle ("frz", "Freeze", false)); add (P::pct ("mix", "Mix", 0.3f));
        add (P::choice ("mode", "Mode", { "Hall", "Plate", "Room", "Shimmer" }, hall).cond ("v27", 1));
    }
    void init() override
    {
        for (auto& x : d) x.prepare ((int) (0.2 * sr)); for (auto& x : pre) x.prepare ((int) (0.45 * sr)); for (auto& x : oct) x.prepare (sr); ea = timeCoef (5, sr); eR = timeCoef (180, sr); for (auto& x : er) x.setHz (9000, sr);
        static const float L[2][6] { { 4.77f, 3.59f, 12.73f, 9.31f, 2.17f, 6.43f }, { 5.03f, 3.83f, 12.21f, 9.71f, 2.39f, 6.11f } }; static const float g[6] { 0.7f, 0.7f, 0.6f, 0.6f, 0.65f, 0.6f };
        for (int c = 0; c < 2; ++c) for (int k = 0; k < 6; ++k) { auto& a = ap[c][k]; a.len = (int) (L[c][k] * 0.001 * sr); a.d.prepare (a.len + 4); a.g = g[k]; }
    }
    void clear() override
    {
        for (auto& x : d) x.reset(); for (auto& x : pre) x.reset(); for (auto& c : ap) for (auto& a : c) a.d.reset(); for (auto& x : lp) x.reset(); for (auto& x : hp) x.reset(); for (auto& x : hc) x.reset(); for (auto& x : er) x.reset(); for (auto& x : oct) x.reset();
        for (int k = 0; k < N; ++k) { len[k].reset(); old[k].reset(); ph[k] = (float) k * 0.125f; } for (auto* x : { &pd, &inG, &wd, &dkR, &early, &tail, &dense, &up, &erT, &fz }) x->reset(); held = -1; env = 0; cross = 1; solid = false;
    }

    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const float T[N] { 31.7f, 37.1f, 41.3f, 47.9f, 53.3f, 61.1f, 67.7f, 73.9f }, rate[N] { 0.31f, 0.43f, 0.57f, 0.67f, 0.79f, 0.89f, 1.03f, 1.19f };
        static const float at[2][E] { { 11.3f, 19.7f, 27.1f, 37.9f, 48.3f, 61.7f, 74.9f, 89.3f }, { 13.1f, 17.9f, 29.3f, 35.3f, 51.1f, 58.7f, 79.1f, 92.3f } }, gain[2][E] { { 0.90f, -0.74f, 0.66f, 0.55f, -0.47f, 0.40f, -0.33f, 0.27f }, { 0.88f, 0.76f, -0.64f, 0.56f, 0.46f, -0.41f, 0.32f, -0.27f } };
        const float ms = 0.001f * (float) sr, step = (float) n / (float) sr; const bool frz = on (freeze), first = held < 0; if (first) { cur = from = ch (mode); frost = frz ? 1.0f : 0.0f; }
        // Freeze takes 60 ms: damping, input, swaying and decay move over together. Size stays fixed meanwhile and glides afterwards
        frost = frz ? juce::jmin (1.0f, frost + step / 0.060f) : juce::jmax (0.0f, frost - step / 0.060f); const float ice = fade (frost); fz.to (ice, n); const float want = 0.25f + 1.5f * v (size); if (first) held = want; else if (frost <= 0) held += (want - held) * (1 - std::exp (-step / 0.120f));
        if (const int m = ch (mode); cross >= 1 && m != cur) { from = cur; cur = m; cross = 0; for (int k = 0; k < N; ++k) old[k] = len[k]; }      // another character: the lines are read at both lengths while one fades into the other
        const auto &K = kind (cur), &F = kind (from); const float sway = (1 - ice) * v (mod) * 0.0006f * (float) sr; float g[N], g0[N];
        for (int k = 0; k < N; ++k)
        {
            ph[k] += rate[k] * step; ph[k] -= std::floor (ph[k]); const float m = sway * (1 + std::sin (twoPi * ph[k])), a = T[k] * K.scale * held, b = T[k] * F.scale * held;
            len[k].to (frost >= 1 ? std::round (a * ms) : a * ms + m, n); old[k].to (frost >= 1 ? std::round (b * ms) : b * ms + m, n); g[k] = std::pow (0.001f, a / v (decay)); g0[k] = std::pow (0.001f, b / v (decay)); lp[k].setHz (juce::jmin (20000.0f, v (damp) * K.bright), sr);
        }
        pd.to (v (predelay) * ms, n); wet.to (v (mixp), n); inG.to (0.5f * (1 - ice), n); wd.to (v (width), n); dkR.to (v (duck), n); early.to (K.early * 0.55f, n); tail.to (K.tail, n); dense.to (K.dense, n); up.to (K.up * (1 - ice), n); erT.to (K.earlyTime * held * ms, n);
        for (auto& h : hp) h.setHz (v (lowcut), sr); for (auto& h : hc) h.setHz (v (highcut), sr); const bool cutHigh = v (highcut) < 19900, still = solid && frost >= 1, two = cross < 1, lift = K.up > 0 || F.up > 0; const float cs = 1.0f / (0.080f * (float) sr); constexpr float H = 0.35355339f;
        for (int i = 0; i < n; ++i)
        {
            pre[0].push (l[i]); pre[1].push (r[i]); const float P0 = pd.next(), w = wet.next(), ig = inG.next(), W = wd.next(), e = early.next(), tl = tail.next(), dn = dense.next(), oc = up.next(), et = erT.next(), q = fz.next(), top = juce::jmax (std::abs (l[i]), std::abs (r[i])); env += (top - env) * (top > env ? ea : eR);
            const float du = 1.0f / (1.0f + dkR.next() * 4 * env); float in[2], x[N], o[2] {}, near[2] {}; if (two) cross = juce::jmin (1.0f, cross + cs); const float cx = two ? fade (cross) : 1.0f;
            for (int c = 0; c < 2; ++c)
            {
                if (e > 1.0e-4f) { for (int k = 0; k < E; ++k) near[c] += pre[c].read (P0 + at[c][k] * et) * gain[c][k]; near[c] = er[c].lp (near[c]) * e; }
                float y = hp[c].hp (pre[c].read (P0)) * ig; for (int k = 0; k < 4; ++k) y = ap[c][k].tick (y); if (dn > 0) { const float z = ap[c][5].tick (ap[c][4].tick (y)); y += (z - y) * dn; } in[c] = y;
            }
            for (int k = 0; k < N; ++k)
            {
                const float t = len[k].next(), t0 = old[k].next(); float y = still ? d[k].at ((int) (t + 0.5f)) : d[k].cubic (t), gk = g[k]; if (two) { y = dsp::mix (d[k].cubic (t0), y, cx); gk = dsp::mix (g0[k], gk, cx); }
                const float f = lp[k].lp (y), keep = dsp::mix (gk, 0.99999f, q); x[k] = dsp::mix (f, y, q) * keep; o[k & 1] += f * keep * ((k & 2) ? -1.0f : 1.0f);      // what is heard always passes Damp, what circulates does not while frozen: Freeze changes no brightness
            }
            float high[2] {}; if (lift) for (int c = 0; c < 2; ++c) high[c] = oct[c].tick (o[c] * 0.5f) * oc;
            for (int s = 1; s < N; s <<= 1) for (int a = 0; a < N; a += 2 * s) for (int b = a; b < a + s; ++b) { const float p = x[b], z = x[b + s]; x[b] = p + z; x[b + s] = p - z; }     // fast Walsh-Hadamard
            for (int k = 0; k < N; ++k) d[k].push (juce::jlimit (-8.0f, 8.0f, in[k & 1] + high[k & 1] * ((k & 4) ? -1.0f : 1.0f) + x[k] * H));
            const float L = 0.45f * o[0] * tl + near[0], R = 0.45f * o[1] * tl + near[1], m = (L + R) * du, s = (L - R) * W * du; float a = m + s, b = m - s; const float ha = hc[0].lp (a), hb = hc[1].lp (b); if (cutHigh) { a = ha; b = hb; }
            l[i] = dsp::mix (l[i], a, w); r[i] = dsp::mix (r[i], b, w);
        }
        solid = frost >= 1;
    }
};
} // namespace

Module* makeReverb() { return new TwoEngines (makeReverb26(), new Reverb()); }
