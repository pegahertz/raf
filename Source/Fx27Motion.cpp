#include "Fx27.h"

using namespace dsp;

void fx27::warmTables() { Sinc<8>::table(); }

//============================================================================== STUTTER, REVERSER, TAPE STOP
// Between two samples: 4-point Hermite. When Pitch/Rep has raised the speed: a sinc that also keeps out what would land above the audible band
void fx27::stutter (const StutterState& s, const StutterKnobs& k, const Settings& set, float* l, float* r, int n)
{
    auto &wr = s.wr; auto &pos = s.pos; const int cap = (int) s.b[0].size() - 4, len = k.len; if (k.repeat && ! s.act) { s.act = true; wr = 0; pos = 0; s.gain = 1; s.rate = 1; } if (! k.repeat && s.fade <= 0) s.act = false;
    set.wet.to (set.mix, n); const float dec = 1 - k.decay * 0.6f, pr = std::pow (2.0f, k.semis / 12.0f), ed = juce::jmin (64.0f, (float) len * 0.25f); const float *L = s.b[0].data(), *R = s.b[1].data();
    for (int i = 0; i < n; ++i)
    {
        const float w = set.wet.next(); if (! s.act) continue; s.fade = juce::jlimit (0.0f, 1.0f, s.fade + (k.repeat ? 1.0f : -1.0f) / 128.0f); if (wr < cap) { s.b[0][(size_t) wr] = l[i]; s.b[1][(size_t) wr] = r[i]; ++wr; }
        const float ph = (float) (pos / len), p = (float) pos, env = juce::jmax (0.0f, juce::jmin (1.0f, p / ed, ((float) len * juce::jmax (0.02f, k.gate) - p) / ed)) * s.gain;
        const bool live = wr < len && s.rate == 1.0f && s.gain == 1.0f; float a = 0, b = 0;      // live: the first pass is the sound itself
        if (live) { a = l[i]; b = r[i]; if (wr >= cap) { a = L[wr - 1]; b = R[wr - 1]; } }
        else
        {
            const int last = juce::jmax (0, wr - 1); const double rp = juce::jlimit (0.0, (double) last, k.reverse ? (1.0 - ph) * (len - 1) : pos);
            if (s.rate > 1.001f) Sinc<8>::read (rp, Sinc<8>::scale (s.rate), 0, [&] (int j, float q) { if (j <= last) { a += L[j] * q; b += R[j] * q; } });
            else
            {
                const int j = (int) rp; const float f = (float) (rp - j); auto cubic = [&] (const float* x) { const float y0 = x[j]; if (f <= 0) return y0; const float ym = x[juce::jmax (0, j - 1)], y1 = x[juce::jmin (last, j + 1)], y2 = x[juce::jmin (last, j + 2)], c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2 * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1); return ((c3 * f + c2) * f + c1) * f + y0; };
                a = cubic (L); b = cubic (R);
            }
        }
        pos += live ? 1.0f : s.rate; if (pos >= len) { pos -= len; s.gain *= dec; s.rate = juce::jlimit (0.1f, 8.0f, s.rate * pr); }
        l[i] = dsp::mix (l[i], a * env, w * s.fade); r[i] = dsp::mix (r[i], b * env, w * s.fade);
    }
}

void fx27::reverser (DelayLine* d, float& p, float len, float smooth, const Settings& set, float* l, float* r, int n)
{
    const float ed = juce::jmax (32.0f, len * 0.5f * smooth); set.wet.to (set.mix, n);
    for (int i = 0; i < n; ++i)
    {
        d[0].push (l[i]); d[1].push (r[i]); if (p >= len) p -= len; const float env = juce::jmax (0.0f, juce::jmin (1.0f, (p + 1) / ed, (len - p) / ed)), w = set.wet.next(), at = 1 + 2 * p;
        l[i] = dsp::mix (l[i], d[0].cubic (at) * env, w); r[i] = dsp::mix (r[i], d[1].cubic (at) * env, w); p += 1;
    }
}

void fx27::tapeStop (DelayLine* d, float& speed, double& lag, bool& was, bool stop, float downMs, float upMs, const Settings& set, float* l, float* r, int n)
{
    const float dn = 1.0f / (downMs * 0.001f * (float) set.sr), up = 1.0f / (upMs * 0.001f * (float) set.sr); set.wet.to (set.mix, n); if (was && ! stop) lag = 0.5 * (1.0 - speed) * (1.0 - speed) / up; was = stop; const double most = d[0].size() - 16;
    for (int i = 0; i < n; ++i)
    {
        d[0].push (l[i]); d[1].push (r[i]); const float w = set.wet.next(); speed = juce::jlimit (0.0f, 1.0f, speed + (stop ? -dn : up)); if (speed >= 1 && ! stop) lag = 0; else lag = juce::jlimit (0.0, most, lag + 1.0 - speed);
        const float g = juce::jmin (1.0f, speed * 8), at = (float) lag; auto read = [at] (const DelayLine& x) { return at < 1 ? x.read (at) : x.cubic (at); };      // closer than one sample the 4-point read would need the future
        l[i] = dsp::mix (l[i], read (d[0]) * g, w); r[i] = dsp::mix (r[i], read (d[1]) * g, w);
    }
}

namespace
{
//============================================================================== CHORUS
// Three voices, each with its own rate: they never line up again, so the ensemble does not throb. The top of the wet sound is rounded off like in a bucket-brigade chip
struct Chorus : Fx
{
    DelayLine d[2]; float ph[3] {}; OnePole top[2][2]; Ramp dep, del;
    Chorus()
    {
        add (P::log ("rate", "Rate", 0.02f, 10, 0.6f, "Hz")); add (P::pct ("depth", "Depth", 0.4f)); add (P::log ("delay", "Delay", 2, 40, 12, "ms"));
        add (P::pct ("spread", "Spread", 0.8f)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void init() override { for (auto& x : d) x.prepare ((int) (0.08 * sr)); for (auto& c : top) for (auto& x : c) x.setHz (11000, sr); }
    void clear() override { for (auto& x : d) x.reset(); for (auto& c : top) for (auto& x : c) x.reset(); for (int k = 0; k < 3; ++k) ph[k] = (float) k / 3.0f; dep.reset(); del.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const float ratio[3] { 1.0f, 1.17f, 0.83f }; float inc[3]; for (int k = 0; k < 3; ++k) inc[k] = v (0) * ratio[k] / (float) sr;
        const float sp = v (3) * 0.25f; dep.to (v (1) * 0.012f * (float) sr * 0.5f, n); del.to (v (2) * 0.001f * (float) sr, n); wet.to (v (4), n);
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < 3; ++k) { ph[k] += inc[k]; ph[k] -= std::floor (ph[k]); } const float D = del.next(), m = dep.next(), w = wet.next();
            for (int c = 0; c < 2; ++c)
            {
                float* b = c ? r : l; d[c].push (b[i]); float o = 0; for (int k = 0; k < 3; ++k) o += d[c].cubic (1 + D + m * (1 + std::sin (twoPi * (ph[k] + (c ? sp : 0.0f)))));
                o = top[c][1].lp (top[c][0].lp (o)); b[i] = dsp::mix (b[i], o * 0.58f, w);
            }
        }
    }
};

//============================================================================== FLANGER
// Through-Zero: the dry sound is 2 ms late, reported to FL as latency, and the inverted wet one sweeps from before it to behind it. Where they meet they cancel completely: the sound of two tape machines
struct Flanger : Fx
{
    enum { rate, depth, delayMs, feedback, width, mixp, zero };
    DelayLine d[2], late[2]; float ph = 0, z[2] {}; Ramp dep, del, fb; LatentConfig* line = nullptr;      // d also carries the feedback, late only the dry sound
    Flanger()
    {
        add (P::log ("rate", "Rate", 0.01f, 10, 0.2f, "Hz")); add (P::pct ("depth", "Depth", 0.6f)); add (P::log ("delay", "Delay", 0.1f, 15, 1.5f, "ms").cond ("tz", 0));
        add (P::bip ("fb", "Feedback", 0.6f)); add (P::lin ("st", "Stereo", 0, 180, 60)); add (P::pct ("mix", "Mix", 0.5f)); add (P::toggle ("tz", "Thru-Zero", false).fixed().cond ("v27", 1));
    }
    int config() const override { return params.getObjectPointerUnchecked (zero)->base.load (std::memory_order_relaxed) >= 0.5f ? 1 : 0; }
    ModuleConfig::Ptr makeConfig (double s) override { auto* c = new LatentConfig(); c->latency = juce::roundToInt (0.002 * s); return c; }
    void adopt (ModuleConfig* c) override { auto* x = static_cast<LatentConfig*> (c); if (x == line) return; line = x; clear(); }
    int  warmUp() const override { return line != nullptr ? line->latency : 0; }
    void init() override { line = nullptr; for (auto& x : d) x.prepare ((int) (0.04 * sr)); for (auto& x : late) x.prepare ((int) (0.003 * sr)); }
    void clear() override { for (auto& x : d) x.reset(); for (auto& x : late) x.reset(); ph = 0; z[0] = z[1] = 0; dep.reset(); del.reset(); fb.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float inc = v (rate) / (float) sr, st = v (width) / 360.0f; fb.to (v (feedback) * 0.95f, n); wet.to (v (mixp), n);
        if (line != nullptr)
        {
            const int mid = line->latency; dep.to (v (depth) * (float) (mid - 2), n);
            for (int i = 0; i < n; ++i)
            {
                ph += inc; ph -= std::floor (ph); const float m = dep.next(), g = fb.next(), w = wet.next();
                for (int c = 0; c < 2; ++c) { float* b = c ? r : l; d[c].push (b[i] + softClip (z[c]) * g); late[c].push (b[i]); z[c] = d[c].cubic ((float) mid + m * std::sin (twoPi * (ph + (c ? st : 0.0f)))); b[i] = dsp::mix (late[c].at (mid), -z[c], w); }
            }
            return;
        }
        dep.to (v (depth) * 0.004f * (float) sr, n); del.to (v (delayMs) * 0.001f * (float) sr, n);
        for (int i = 0; i < n; ++i)
        {
            ph += inc; ph -= std::floor (ph); const float D = del.next(), m = dep.next(), g = fb.next(), w = wet.next();
            for (int c = 0; c < 2; ++c)
            {
                float* b = c ? r : l; d[c].push (b[i] + softClip (z[c]) * g);
                z[c] = d[c].cubic (1 + D + m * (0.5f + 0.5f * std::sin (twoPi * (ph + (c ? st : 0.0f))))); b[i] = dsp::mix (b[i], z[c], w);
            }
        }
    }
};

//============================================================================== PHASER
// The sweep is computed for every sample. All-passes that a larger Stages adds start empty and fade in; both chains share the stages they have in common
struct Phaser : Fx
{
    float s[2][12] {}, z[2] {}, ph = 0, cross = 1; Ramp hz, dep, fbR; int cur = 0, from = 0;
    Phaser()
    {
        add (P::log ("rate", "Rate", 0.01f, 10, 0.3f, "Hz")); add (P::pct ("depth", "Depth", 0.6f)); add (P::log ("freq", "Center", 80, 8000, 800, "Hz"));
        add (P::choice ("stages", "Stages", { "2", "4", "6", "8", "12" }, 2)); add (P::bip ("fb", "Feedback", 0.5f)); add (P::lin ("st", "Stereo", 0, 180, 60)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void clear() override { juce::zeromem (s, sizeof (s)); z[0] = z[1] = ph = 0; hz.reset(); dep.reset(); fbR.reset(); cur = 0; cross = 1; }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const int S[] { 2, 4, 6, 8, 12 }; const int want = S[ch (3)]; if (cur == 0) cur = from = want; if (cross >= 1 && want != cur) { from = cur; cur = want; cross = 0; for (auto& x : s) for (int k = from; k < 12; ++k) x[k] = 0; }
        const float inc = v (0) / (float) sr, off = v (5) / 360.0f, cs = 1.0f / (0.012f * (float) sr), T = pi / (float) sr, most = (float) sr * 0.45f; hz.to (std::log2 (v (2)), n); dep.to (2.5f * v (1), n); fbR.to (v (4) * 0.92f, n); wet.to (v (6), n);
        for (int i = 0; i < n; ++i)
        {
            ph += inc; ph -= std::floor (ph); const float w = wet.next(), f0 = hz.next(), dp = dep.next(), fb = fbR.next(); if (cross < 1) cross = juce::jmin (1.0f, cross + cs); const int longer = cross < 1 ? juce::jmax (cur, from) : cur; const float cx = fade (cross);
            for (int c = 0; c < 2; ++c)
            {
                const float t = juce::dsp::FastMathApproximations::tan (T * juce::jlimit (20.0f, most, std::exp2 (f0 + dp * std::sin (twoPi * (ph + (c ? off : 0.0f)))))), a = (t - 1) / (t + 1);
                float* b = c ? r : l; float x = b[i] + softClip (z[c]) * fb, now = 0, before = 0;
                for (int k = 0; k < longer; ++k) { const float y = a * x + s[c][k]; s[c][k] = x - a * y; x = y; if (k + 1 == cur) now = x; if (k + 1 == from) before = x; }
                if (cross < 1) now = dsp::mix (before, now, cx); z[c] = now; b[i] = dsp::mix (b[i], now, w);
            }
        }
    }
};
} // namespace

Module* makeChorus()  { return new TwoEngines (makeChorus26(), new Chorus()); }
Module* makeFlanger() { return new TwoEngines (makeFlanger26(), new Flanger()); }
Module* makePhaser()  { return new TwoEngines (makePhaser26(), new Phaser()); }
