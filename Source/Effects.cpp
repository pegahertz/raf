#include "Loudness.h"
#include "Fx27.h"
#include "ValueText.h"

using namespace dsp;

namespace
{
//============================================================================== UTILITY
struct Gain : Fx
{
    Ramp gl, gr;
    Gain() { add (P::lin ("gain", "Gain", -60, 24, 0, "dB")); add (P::bip ("pan", "Pan", 0)); add (P::toggle ("inv", "Invert", false)); }
    void clear() override { gl.reset(); gr.reset(); }
    bool softCeiling() const override { return false; }           // plain gain: headroom inside the chain is preserved
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float g = db (v (0)) * (on (2) ? -1.0f : 1.0f), p = v (1);
        gl.to (g * juce::jmin (1.0f, 1.0f - p), n); gr.to (g * juce::jmin (1.0f, 1.0f + p), n);
        for (int i = 0; i < n; ++i) { l[i] *= gl.next(); r[i] *= gr.next(); }
    }
};

struct Stereo : Fx
{
    Ramp mg, sg, hd; OnePole bass; DelayLine dl, dr;
    Stereo()
    {
        add (P::lin ("width", "Width", 0, 2, 1, "%")); add (P::lin ("mid", "Mid", -60, 12, 0, "dB")); add (P::lin ("side", "Side", -60, 12, 0, "dB"));
        add (P::lin ("haas", "Haas", -30, 30, 0, "ms")); add (P::log ("mono", "Bass Mono", 20, 500, 20, "Hz"));
    }
    void init() override { dl.prepare ((int) (0.04 * sr)); dr.prepare ((int) (0.04 * sr)); }
    void clear() override { mg.reset(); sg.reset(); hd.reset(); bass.reset(); dl.reset(); dr.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        mg.to (db (v (1)), n); sg.to (db (v (2)) * v (0), n); hd.to (v (3) * 0.001f * (float) sr, n); bass.setHz (v (4), sr);
        const bool mono = v (4) > 21.0f;
        for (int i = 0; i < n; ++i)
        {
            const float m = 0.5f * (l[i] + r[i]) * mg.next();
            float s = 0.5f * (l[i] - r[i]) * sg.next();
            const float low = bass.lp (s); if (mono) s -= low;
            dl.push (m + s); dr.push (m - s);
            const float d = hd.next();
            l[i] = dl.read (juce::jmax (0.0f, -d)); r[i] = dr.read (juce::jmax (0.0f, d));
        }
    }
};

//============================================================================== FILTERS
struct Comb : Fx
{
    DelayLine d[2]; OnePole lp[2]; Ramp len, fb;
    Comb()
    {
        add (P::log ("freq", "Freq", 20, 5000, 220, "Hz")); add (P::bip ("fb", "Feedback", 0.7f)); add (P::log ("damp", "Damp", 300, 20000, 12000, "Hz"));
        add (P::lin ("spread", "Spread", 0, 12, 0, "st")); add (P::pct ("mix", "Mix", 0.5f));
    }
    void init() override { for (auto& x : d) x.prepare ((int) (sr / 15)); }
    void clear() override { for (auto& x : d) x.reset(); for (auto& x : lp) x.reset(); len.reset(); fb.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        len.to ((float) sr / v (0), n); fb.to (v (1) * 0.985f, n); wet.to (v (4), n); const float sp = std::pow (2.0f, -v (3) / 12.0f);
        for (auto& x : lp) x.setHz (v (2), sr);
        for (int i = 0; i < n; ++i)
        {
            const float dl = len.next(), g = fb.next(), w = wet.next();
            for (int c = 0; c < 2; ++c)
            {
                float* b = c ? r : l; const float y = b[i] + g * lp[c].lp (d[c].cubic (juce::jmax (1.0f, dl * (c ? sp : 1.0f) - 1.0f)));
                d[c].push (softClip (y * 0.25f) * 4.0f); b[i] = dsp::mix (b[i], y, w);
            }
        }
    }
};

struct Resonator : Fx
{
    static constexpr int N = 4; DelayLine d[2][N]; OnePole lp[2][N]; Ramp len[N];
    Resonator()
    {
        auto note = P::lin ("note", "Note", 24, 96, 48);
        note.inNotes = true; note.textFn = [] (float x) { const float m = 24 + x * 72; return juce::MidiMessage::getMidiNoteName (juce::roundToInt (m), true, true, 4); };
        note.parseFn = [] (const juce::String& s) -> std::optional<float> { if (const auto m = ValueText::midiNote (s)) return juce::jlimit (0.0f, 1.0f, ((float) *m - 24) / 72); return {}; };
        add (note); add (P::choice ("chord", "Chord", { "Single", "Octave", "Fifth", "Major", "Minor", "Sus4", "Min7" }, 0));
        add (P::log ("decay", "Decay", 50, 8000, 900, "ms")); add (P::log ("damp", "Bright", 300, 20000, 6000, "Hz"));
        add (P::choice ("tim", "Timbre", { "Saw", "Square" }, 0)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void init() override { for (auto& c : d) for (auto& x : c) x.prepare ((int) (sr / 25)); }
    void clear() override { for (auto& c : d) for (auto& x : c) x.reset(); for (auto& c : lp) for (auto& x : c) x.reset(); for (auto& x : len) x.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const int iv[7][N] { { 0, 0, 0, 0 }, { 0, 12, 0, 0 }, { 0, 7, 12, 0 }, { 0, 4, 7, 12 }, { 0, 3, 7, 12 }, { 0, 5, 7, 12 }, { 0, 3, 7, 10 } };
        static const int cnt[7] { 1, 2, 3, 4, 4, 4, 4 };
        const int cd = ch (1), k = cnt[cd]; const bool sq = ch (4) == 1; float g[N];
        for (int j = 0; j < k; ++j)
        {
            const float hz = 440.0f * std::pow (2.0f, (v (0) + (float) iv[cd][j] - 69) / 12.0f), per = (float) sr / hz * (sq ? 0.5f : 1.0f);
            len[j].to (per, n); g[j] = std::pow (0.001f, per / (v (2) * 0.001f * (float) sr)) * (sq ? -1.0f : 1.0f);
            for (int c = 0; c < 2; ++c) lp[c][j].setHz (v (3), sr);
        }
        wet.to (v (5), n); const float norm = 0.35f / std::sqrt ((float) k);
        for (int i = 0; i < n; ++i)
        {
            const float w = wet.next(); float o[2] {};
            for (int j = 0; j < k; ++j)
            {
                const float L = len[j].next();
                for (int c = 0; c < 2; ++c)
                {
                    const float y = (c ? r : l)[i] + g[j] * lp[c][j].lp (d[c][j].cubic (juce::jmax (1.0f, L * (c ? 1.0015f : 1.0f) - 1.5f)));
                    d[c][j].push (juce::jlimit (-8.0f, 8.0f, y)); o[c] += y;
                }
            }
            l[i] = dsp::mix (l[i], o[0] * norm, w); r[i] = dsp::mix (r[i], o[1] * norm, w);
        }
    }
};

//============================================================================== DISTORTION
struct Bitcrush : Fx
{
    float ph = 1, hl = 0, hr = 0; Rng rng;
    Bitcrush() { add (P::log ("rate", "Rate", 200, 48000, 12000, "Hz")); add (P::lin ("bits", "Bits", 1, 16, 10)); add (P::pct ("jit", "Jitter", 0)); add (P::pct ("mix", "Mix", 1)); }
    void clear() override { ph = 1; hl = hr = 0; }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float inc = juce::jmin (1.0f, v (0) / (float) sr), q = std::pow (2.0f, v (1) - 1.0f), jit = v (2); wet.to (v (3), n);
        for (int i = 0; i < n; ++i)
        {
            ph += inc * (1 + jit * rng.bip());
            if (ph >= 1 || inc >= 0.999f) { ph -= std::floor (ph); hl = std::round (l[i] * q) / q; hr = std::round (r[i] * q) / q; }
            const float w = wet.next(); l[i] = dsp::mix (l[i], hl, w); r[i] = dsp::mix (r[i], hr, w);
        }
    }
};

//============================================================================== PITCH / FREQUENCY
struct RingMod : Fx
{
    bool canHearSide() const override { return true; }
    float ph = 0; Ramp fr, am;
    RingMod()
    {
        add (P::choice ("src", "Source", { "Sine", "Triangle", "Square", "Sidechain" }, 0)); add (P::log ("freq", "Freq", 0.5f, 10000, 200, "Hz"));
        add (P::pct ("am", "AM-RM", 1)); add (P::lin ("st", "Stereo", 0, 180, 0)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void clear() override { ph = 0; fr.reset(); am.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        fr.to (v (1) / (float) sr, n); am.to (v (2), n); wet.to (v (4), n); const int s = ch (0); const float off = v (3) / 360.0f;
        const float dt = juce::jmax (1.0e-6f, v (1) / (float) sr); auto blep = [dt] (float p) { if (p < dt) { p /= dt; return p + p - p * p - 1; } if (p > 1 - dt) { p = (p - 1) / dt; return p * p + p + p + 1; } return 0.0f; };      // aliasing of the square wave
        auto osc = [&] (float p) { p -= std::floor (p); if (s == 0) return std::sin (twoPi * p); if (s == 1) return 1 - 4 * std::abs (p - 0.5f); float h = p + 0.5f; h -= std::floor (h); return (p < 0.5f ? 1.0f : -1.0f) + blep (p) - blep (h); };
        for (int i = 0; i < n; ++i)
        {
            ph += fr.next(); ph -= std::floor (ph); const float a = am.next(), w = wet.next(); float ml, mr;
            if (s == 3) { ml = ci.sideL ? ci.sideL[i] : 0; mr = ci.sideR ? ci.sideR[i] : 0; } else { ml = osc (ph); mr = osc (ph + off); }
            l[i] = dsp::mix (l[i], l[i] * dsp::mix (0.5f + 0.5f * ml, ml, a), w); r[i] = dsp::mix (r[i], r[i] * dsp::mix (0.5f + 0.5f * mr, mr, a), w);
        }
    }
};

struct FreqShift : Fx
{
    Hilbert h[2]; double ph = 0; float fbz[2] {}; Ramp hz;
    FreqShift()
    {
        add (P::choice ("range", "Range", { "10 Hz", "100 Hz", "1 kHz", "5 kHz" }, 1)); add (P::bip ("shift", "Shift", 0.2f)); add (P::toggle ("opp", "Opposite", false));
        add (P::pct ("fb", "Feedback", 0)); add (P::pct ("mix", "Mix", 1));
    }
    void clear() override { h[0].reset(); h[1].reset(); ph = 0; fbz[0] = fbz[1] = 0; hz.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const float R[] { 10, 100, 1000, 5000 };
        hz.to (v (1) * R[ch (0)] / (float) sr, n); wet.to (v (4), n); const float fb = v (3) * 0.9f; const bool opp = on (2);
        for (int i = 0; i < n; ++i)
        {
            ph += hz.next(); ph -= std::floor (ph); const float c = std::cos (twoPi * (float) ph), s = std::sin (twoPi * (float) ph), w = wet.next();
            for (int k = 0; k < 2; ++k)
            {
                float* b = k ? r : l; float I, Q; h[k].tick (b[i] + softClip (fbz[k]) * fb, I, Q);
                const float o = I * c + Q * s * ((k && opp) ? -1.0f : 1.0f); fbz[k] = o; b[i] = dsp::mix (b[i], o, w);
            }
        }
    }
};

struct PitchShift : Fx
{
    DelayLine d[2]; float ph = 0, pos[2] { 4, 4 }, fz[2] {}; Ramp rt, lpAmt; SteepLp lp; bool filtering = false;
    // Start the new segment where it best overlaps the waveform of the playing one (avoids phase cancellation)
    float align (float start, float other) const
    {
        auto score = [&] (float cand)
        {
            float xy = 0, yy = 1.0e-9f;
            for (int i = 0; i < 64; ++i) { const float t = (float) (i * 5), x = d[0].read (other + t) + d[1].read (other + t), y = d[0].read (cand + t) + d[1].read (cand + t); xy += x * y; yy += y * y; }
            return xy / std::sqrt (yy);
        };
        float best = start, bs = -1.0e9f; const int range = (int) (0.014 * sr);
        for (int k = 0; k < range; k += 4) { const float s = score (start + (float) k); if (s > bs) { bs = s; best = start + (float) k; } }
        const float c = best; for (int k = -3; k <= 3; ++k) { const float t = c + (float) k; if (t < start) continue; const float s = score (t); if (s > bs) { bs = s; best = t; } }
        return best;
    }
    PitchShift()
    {
        add (P::lin ("semi", "Pitch", -24, 24, 0, "st")); add (P::lin ("cent", "Fine", -100, 100, 0, "ct")); add (P::log ("grain", "Grain", 10, 250, 60, "ms"));
        add (P::pct ("fb", "Feedback", 0)); add (P::pct ("mix", "Mix", 1));
    }
    void init() override { for (auto& x : d) x.prepare ((int) (0.9 * sr)); }
    void clear() override { for (auto& x : d) x.reset(); ph = 0; pos[0] = pos[1] = 4; fz[0] = fz[1] = 0; rt.reset(); lpAmt.reset(); lp.reset(); filtering = false; }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float size = v (2) * 0.001f * (float) sr, fb = v (3) * 0.9f, ratio = std::pow (2.0f, (v (0) + v (1) * 0.01f) / 12.0f); rt.to (ratio, n); wet.to (v (4), n);
        // When shifting up, highs that would land above the audible band are filtered out first; otherwise they fold back
        const float need = juce::jlimit (0.0f, 1.0f, (ratio - 1) / 0.06f); lpAmt.to (need, n); if (need > 0 || lpAmt.cur > 0) { if (! filtering) lp.reset(); filtering = true; lp.to (0.42f * (float) sr / juce::jmax (1.0f, ratio), sr, n); } else filtering = false;
        for (int i = 0; i < n; ++i)
        {
            const float rate = rt.next(), old = ph, w = wet.next(); ph += 1.0f / size;
            const float la = lpAmt.next(); if (filtering) lp.next();
            for (int c = 0; c < 2; ++c) { float x = (c ? r : l)[i] + softClip (fz[c]) * fb; if (filtering) x = dsp::mix (x, lp.tick (c, x), la); d[c].push (x); }
            for (float& p : pos) p += 1 - rate;
            const float start = 4 + juce::jmax (0.0f, rate - 1) * size;
            if (old < 0.5f && ph >= 0.5f) pos[1] = align (start, pos[0]);
            if (ph >= 1) { ph -= 1; pos[0] = align (start, pos[1]); }
            const float g1 = hann (ph), g2 = 1 - g1;
            for (int c = 0; c < 2; ++c) { float* b = c ? r : l; const float o = d[c].cubic (pos[0]) * g1 + d[c].cubic (pos[1]) * g2; fz[c] = o; b[i] = dsp::mix (b[i], o, w); }
        }
    }
};

//============================================================================== MODULATION FX
struct Chorus : Fx
{
    DelayLine d[2]; float ph = 0; Ramp dep, del;
    Chorus()
    {
        add (P::log ("rate", "Rate", 0.02f, 10, 0.6f, "Hz")); add (P::pct ("depth", "Depth", 0.4f)); add (P::log ("delay", "Delay", 2, 40, 12, "ms"));
        add (P::pct ("spread", "Spread", 0.8f)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void init() override { for (auto& x : d) x.prepare ((int) (0.08 * sr)); }
    void clear() override { for (auto& x : d) x.reset(); ph = 0; dep.reset(); del.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float inc = v (0) / (float) sr, sp = v (3) * 0.25f; dep.to (v (1) * 0.012f * (float) sr * 0.5f, n); del.to (v (2) * 0.001f * (float) sr, n); wet.to (v (4), n);
        for (int i = 0; i < n; ++i)
        {
            ph += inc; ph -= std::floor (ph); const float D = del.next(), m = dep.next(), w = wet.next();
            for (int c = 0; c < 2; ++c)
            {
                float* b = c ? r : l; d[c].push (b[i]); float o = 0;
                for (int k = 0; k < 3; ++k) o += d[c].cubic (1 + D + m * (1 + std::sin (twoPi * (ph + (float) k / 3.0f + (c ? sp : 0.0f)))));
                b[i] = dsp::mix (b[i], o * 0.55f, w);
            }
        }
    }
};

struct Flanger : Fx
{
    DelayLine d[2]; float ph = 0, z[2] {}; Ramp dep, del, fb;
    Flanger()
    {
        add (P::log ("rate", "Rate", 0.01f, 10, 0.2f, "Hz")); add (P::pct ("depth", "Depth", 0.6f)); add (P::log ("delay", "Delay", 0.1f, 15, 1.5f, "ms"));
        add (P::bip ("fb", "Feedback", 0.6f)); add (P::lin ("st", "Stereo", 0, 180, 60)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void init() override { for (auto& x : d) x.prepare ((int) (0.04 * sr)); }
    void clear() override { for (auto& x : d) x.reset(); ph = 0; z[0] = z[1] = 0; dep.reset(); del.reset(); fb.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float inc = v (0) / (float) sr, st = v (4) / 360.0f; dep.to (v (1) * 0.004f * (float) sr, n); del.to (v (2) * 0.001f * (float) sr, n); fb.to (v (3) * 0.95f, n); wet.to (v (5), n);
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

struct Phaser : Fx
{
    float s[2][12] {}, z[2] {}, ph = 0; Ramp ca[2];
    Phaser()
    {
        add (P::log ("rate", "Rate", 0.01f, 10, 0.3f, "Hz")); add (P::pct ("depth", "Depth", 0.6f)); add (P::log ("freq", "Center", 80, 8000, 800, "Hz"));
        add (P::choice ("stages", "Stages", { "2", "4", "6", "8", "12" }, 2)); add (P::bip ("fb", "Feedback", 0.5f)); add (P::lin ("st", "Stereo", 0, 180, 60)); add (P::pct ("mix", "Mix", 0.5f));
    }
    void clear() override { juce::zeromem (s, sizeof (s)); z[0] = z[1] = ph = 0; ca[0].reset(); ca[1].reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        static const int S[] { 2, 4, 6, 8, 12 }; const int st = S[ch (3)]; const float fb = v (4) * 0.92f; ph += v (0) * (float) n / (float) sr; ph -= std::floor (ph); wet.to (v (6), n);
        float a[2]; for (int c = 0; c < 2; ++c)
        {
            const float hz = v (2) * std::pow (2.0f, 2.5f * v (1) * std::sin (twoPi * (ph + (c ? v (5) / 360.0f : 0.0f))));
            const float t = std::tan (pi * juce::jlimit (20.0f, (float) sr * 0.45f, hz) / (float) sr); ca[c].to ((t - 1) / (t + 1), n);
        }
        for (int i = 0; i < n; ++i)
        {
            const float w = wet.next(); a[0] = ca[0].next(); a[1] = ca[1].next();
            for (int c = 0; c < 2; ++c)
            {
                float* b = c ? r : l; float x = b[i] + softClip (z[c]) * fb;
                for (int k = 0; k < st; ++k) { const float y = a[c] * x + s[c][k]; s[c][k] = x - a[c] * y; x = y; }
                z[c] = x; b[i] = dsp::mix (b[i], x, w);
            }
        }
    }
};

//============================================================================== TIME
struct Stutter : Fx
{
    std::vector<float> b[2]; int wr = 0; double pos = 0; bool act = false; float fade = 0, gain = 1, rate = 1;
    Stutter()
    {
        add (P::toggle ("on", "Repeat", false)); add (P::div ("div", "Length", 14)); add (P::pct ("gate", "Gate", 1)); add (P::pct ("decay", "Decay", 0)); add (P::lin ("pitch", "Pitch/Rep", -12, 12, 0, "st"));
        add (P::toggle ("rev", "Reverse", false)); add (P::pct ("mix", "Mix", 1)); add (P::toggle ("v27", "2.7 Engine", true).fixed().hide()); fx27::warmTables();
    }
    void init() override { for (auto& x : b) x.assign ((size_t) (8 * sr) + 8, 0.0f); }
    void clear() override { act = false; fade = 0; wr = 0; }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const bool want = on (0); const int cap = (int) b[0].size() - 4, len = juce::jlimit (32, cap, (int) (SyncDiv::beats (ch (1)) * ci.samplesPerBeat()));
        if (on (7)) { fx27::stutter ({ b, wr, pos, act, fade, gain, rate }, { want, on (5), len, v (2), v (3), v (4) }, { sr, wet, v (6) }, l, r, n); return; }
        if (want && ! act) { act = true; wr = 0; pos = 0; gain = 1; rate = 1; }
        if (! want && fade <= 0) act = false;
        wet.to (v (6), n); const float gate = v (2), dec = 1 - v (3) * 0.6f, pr = std::pow (2.0f, v (4) / 12.0f); const bool rev = on (5); const float ed = juce::jmin (64.0f, (float) len * 0.25f);
        for (int i = 0; i < n; ++i)
        {
            const float w = wet.next(); if (! act) continue;
            fade = juce::jlimit (0.0f, 1.0f, fade + (want ? 1.0f : -1.0f) / 128.0f);
            if (wr < cap) { b[0][(size_t) wr] = l[i]; b[1][(size_t) wr] = r[i]; ++wr; }
            const float ph = (float) (pos / len), p = (float) pos; float env = juce::jmin (1.0f, p / ed, ((float) len * juce::jmax (0.02f, gate) - p) / ed); env = juce::jmax (0.0f, env);
            const bool firstPass = pos < 1.0e9 && wr < len && rate == 1.0f && gain == 1.0f;      // first pass: live sound
            const double rp = firstPass ? wr - 1 : juce::jlimit (0.0, (double) juce::jmax (1, wr - 2), rev ? (1.0 - ph) * (len - 1) : pos); const size_t k = (size_t) rp; const float f = (float) (rp - (double) k);
            const float a = (b[0][k] + (f > 0 ? (b[0][k + 1] - b[0][k]) * f : 0)) * gain * env, c = (b[1][k] + (f > 0 ? (b[1][k + 1] - b[1][k]) * f : 0)) * gain * env;
            pos += firstPass ? 1.0f : rate; if (pos >= len) { pos -= len; gain *= dec; rate = juce::jlimit (0.1f, 8.0f, rate * pr); }
            l[i] = dsp::mix (l[i], a, w * fade); r[i] = dsp::mix (r[i], c, w * fade);
        }
    }
};

struct Reverser : Fx
{
    DelayLine d[2]; float p = 0;
    Reverser() { add (P::div ("div", "Length", 8)); add (P::pct ("xf", "Smooth", 0.2f)); add (P::pct ("mix", "Mix", 1)); add (P::toggle ("v27", "2.7 Engine", true).fixed().hide()); }
    void init() override { for (auto& x : d) x.prepare ((int) (16 * sr)); }
    void clear() override { for (auto& x : d) x.reset(); p = 0; }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const double beats = SyncDiv::beats (ch (0)); const float len = juce::jlimit (64.0f, (float) d[0].size() * 0.49f, (float) (beats * ci.samplesPerBeat()));
        if (ci.playing) { const double q = ci.ppq / beats; const float t = (float) (q - std::floor (q)) * len; if (std::abs (t - p) > 64 && std::abs (t - p) < len - 64) p = t; }
        if (on (3)) { if (p >= len) p = std::fmod (p, len); fx27::reverser (d, p, len, v (1), { sr, wet, v (2) }, l, r, n); return; }
        const float ed = juce::jmax (32.0f, len * 0.5f * v (1)); wet.to (v (2), n); if (p >= len) p = std::fmod (p, len);      // when Length gets shorter the position must not stay outside the slice
        for (int i = 0; i < n; ++i)
        {
            d[0].push (l[i]); d[1].push (r[i]); if (p >= len) p -= len;
            const float env = juce::jmax (0.0f, juce::jmin (1.0f, (p + 1) / ed, (len - p) / ed)), w = wet.next(); l[i] = dsp::mix (l[i], d[0].read (2 * p) * env, w); r[i] = dsp::mix (r[i], d[1].read (2 * p) * env, w); p += 1;
        }
    }
};

struct TapeStop : Fx
{
    DelayLine d[2]; float speed = 1; double lag = 0; bool was = false;
    TapeStop() { add (P::toggle ("stop", "Stop", false)); add (P::log ("down", "Stop Time", 30, 4000, 600, "ms")); add (P::log ("up", "Start Time", 10, 4000, 200, "ms")); add (P::pct ("mix", "Mix", 1)); add (P::toggle ("v27", "2.7 Engine", true).fixed().hide()); }
    void init() override { for (auto& x : d) x.prepare ((int) (6 * sr)); }
    void clear() override { for (auto& x : d) x.reset(); speed = 1; lag = 0; was = false; }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        if (on (4)) { fx27::tapeStop (d, speed, lag, was, on (0), v (1), v (2), { sr, wet, v (3) }, l, r, n); return; }
        const bool st = on (0); const float dn = 1.0f / (v (1) * 0.001f * (float) sr), up = 1.0f / (v (2) * 0.001f * (float) sr); wet.to (v (3), n);
        if (was && ! st) lag = 0.5 * (1.0 - speed) * (1.0 - speed) / up;      // when speeding up, start just far enough back to catch up with the live sound exactly
        was = st; const double maxL = d[0].size() - 16;
        for (int i = 0; i < n; ++i)
        {
            d[0].push (l[i]); d[1].push (r[i]); const float w = wet.next();
            speed = juce::jlimit (0.0f, 1.0f, speed + (st ? -dn : up)); if (speed >= 1 && ! st) lag = 0; else lag = juce::jlimit (0.0, maxL, lag + 1.0 - speed);
            const float g = juce::jmin (1.0f, speed * 8); l[i] = dsp::mix (l[i], d[0].read ((float) lag) * g, w); r[i] = dsp::mix (r[i], d[1].read ((float) lag) * g, w);
        }
    }
};

//============================================================================== DYNAMICS (Compressor, Multiband, Limiter: FxDynamics.cpp)
struct Gate : Fx
{
    bool canHearSide() const override { return true; }
    float env = 0, g = 0; int hold = 0; bool open = false;
    Gate()
    {
        add (P::lin ("thr", "Threshold", -80, 0, -40, "dB")); add (P::log ("att", "Attack", 0.05f, 100, 0.5f, "ms")); add (P::log ("hold", "Hold", 1, 1000, 20, "ms")); add (P::log ("rel", "Release", 2, 2000, 80, "ms"));
        add (P::lin ("range", "Range", -60, 0, -60, "dB")); add (P::toggle ("sc", "Sidechain", false));
    }
    void clear() override { env = g = 0; hold = 0; open = false; }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const float T = db (v (0) + 0.001f) + 1.0e-5f, a = timeCoef (v (1), sr), re = timeCoef (v (3), sr), fl = db (v (4)), ed = timeCoef (15, sr); const int H = (int) (v (2) * 0.001f * (float) sr); const bool sc = on (5);
        for (int i = 0; i < n; ++i)
        {
            const float x = sc ? (ci.sideL ? juce::jmax (std::abs (ci.sideL[i]), std::abs (ci.sideR[i])) : 0.0f) : juce::jmax (std::abs (l[i]), std::abs (r[i])); env = juce::jmax (x, env - env * ed);
            if (env > T) { open = true; hold = H; } else if (env < T * 0.7f && --hold <= 0) open = false;
            g += ((open ? 1.0f : 0.0f) - g) * (open ? a : re); const float k = fl + (1 - fl) * g; l[i] *= k; r[i] *= k;
        }
    }
};

struct Transient : Fx
{
    float f = 0, s = 0, gs = 0; Ramp ro;
    Transient() { add (P::bip ("att", "Attack", 0.3f)); add (P::bip ("sus", "Sustain", 0)); add (P::log ("speed", "Speed", 2, 80, 15, "ms")); add (P::lin ("out", "Output", -24, 12, 0, "dB")); }
    void clear() override { f = s = gs = 0; ro.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float fa = timeCoef (0.5f, sr), sa = timeCoef (v (2), sr), fr = timeCoef (v (2) * 2, sr), sr2 = timeCoef (v (2) * 12, sr), A = v (0) * 18, S = v (1) * 18, sm = timeCoef (0.7f, sr); ro.to (v (3), n);
        for (int i = 0; i < n; ++i)
        {
            const float x = juce::jmax (std::abs (l[i]), std::abs (r[i])) + 1.0e-5f; f += (x - f) * (x > f ? fa : fr); s += (x - s) * (x > s ? sa : sr2); const float d = juce::jlimit (-1.0f, 1.0f, toDb (f / juce::jmax (1.0e-6f, s)) / 12.0f);
            gs += ((d > 0 ? d * A : -d * S) - gs) * sm; const float g = std::pow (10.0f, (gs + ro.next()) * 0.05f); l[i] *= g; r[i] *= g;
        }
    }
};

// 16-step gate locked to the tempo: the step height sets the level
struct TranceGate : Fx
{
    enum { div, len, gate, att, rel, swing, depth, first }; float g = 1; Ramp dp;
    TranceGate()
    {
        add (P::div ("div", "Rate", 14)); add (P::lin ("len", "Steps", 1, 16, 16)); add (P::pct ("gate", "Length", 0.75f)); add (P::log ("att", "Attack", 0.5f, 100, 2, "ms")); add (P::log ("rel", "Release", 1, 500, 12, "ms")); add (P::lin ("swing", "Swing", 0, 0.6f, 0, "%")); add (P::pct ("depth", "Depth", 1));
        static const float pat[16] { 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0 }; for (int i = 0; i < 16; ++i) add (P::pct (("s" + juce::String (i)).toRawUTF8(), "Step", pat[i]).hide());
    }
    void clear() override { g = 1; dp.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const double inc = 1.0 / (ci.samplesPerBeat() * SyncDiv::beats (ch (div))), at = ci.ppq / SyncDiv::beats (ch (div)); const int L = juce::jlimit (1, 16, juce::roundToInt (v (len))); const float a = timeCoef (v (att), sr), re = timeCoef (v (rel), sr), gl = v (gate); const double sw = v (swing); dp.to (v (depth), n); int step = 0;
        for (int i = 0; i < n; ++i)
        {
            const double q = at + i * inc, pair = std::floor (q * 0.5) * 2, x = q - pair, mid = 1 + sw; const bool odd = x >= mid; const auto k = (juce::int64) pair + (odd ? 1 : 0); step = (int) (((k % L) + L) % L); const float fr = (float) (odd ? (x - mid) / (2 - mid) : x / mid);
            const float t = fr < gl || gl > 0.995f ? v (first + step) : 0.0f; g += (t - g) * (t > g ? a : re); const float m = 1 + (g - 1) * dp.next(); l[i] *= m; r[i] *= m;
        }
        phaseUi.store (((float) step + 0.5f) / (float) L, std::memory_order_relaxed);
    }
};

template <typename T> ModuleInfo info (const char* type, const char* name, const char* cat)
{
    const juce::String t (type), nm (name);
    return { t, nm, cat, [t, nm] () -> Module* { auto* m = new T(); m->type = t; m->name = nm; return m; } };
}
ModuleInfo info (const char* type, const char* name, const char* cat, Module* (*make)())
{
    const juce::String t (type), nm (name); return { t, nm, cat, [t, nm, make] () -> Module* { auto* m = make(); m->type = t; m->name = nm; return m; } };
}
} // namespace

const std::vector<ModuleInfo>& getModuleRegistry()
{
    static const std::vector<ModuleInfo> list {
        info ("filter", "Filter", "Filter", makeFilter),            info ("ladder", "Ladder Filter", "Filter", makeLadder),   info ("eq3", "3-Band EQ", "Filter", makeEq3),  info ("proeq", "Pro EQ", "Filter", makeProEq),
        info ("formant", "Formant Filter", "Filter", makeFormant),  info<Comb> ("comb", "Comb Filter", "Filter"),         info<Resonator> ("reson", "Resonator", "Filter"), info ("disp", "Disperser", "Filter", makeDisperser),
        info ("dist", "Drive", "Distortion", makeDrive),  info<Bitcrush> ("crush", "Bitcrush", "Distortion"), info ("erosion", "Erosion", "Distortion", makeErosion),
        info ("comp", "Compressor", "Dynamics", makeCompressor),    info ("multi", "Multiband OTT", "Dynamics", makeMultiband), info ("limit", "Limiter", "Dynamics", makeLimiter),
        info<Gate> ("gate", "Gate", "Dynamics"),                info ("trans", "Transient Shaper", "Dynamics", makeTransient), info<TranceGate> ("tgate", "Trance Gate", "Dynamics"),
        info ("chorus", "Chorus", "Modulation", makeChorus),    info ("flanger", "Flanger", "Modulation", makeFlanger), info ("phaser", "Phaser", "Modulation", makePhaser),
        info ("pitch", "Pitch Shifter", "Pitch", makePitchShifter),   info<FreqShift> ("fshift", "Frequency Shifter", "Pitch"), info<RingMod> ("ring", "Ring Mod", "Pitch"),
        info ("delay", "Delay", "Time", makeDelay),                 info ("reverb", "Reverb", "Time", makeReverb),            info ("grain", "Granulator", "Time", makeGranulator), info ("vari", "Time / Tape", "Time", makeTimeTape), info ("tshape", "Time Shaper", "Time", makeTimeShaper), info ("spect", "Spectral FX", "Time", makeSpectral),
        info<Stutter> ("stutter", "Stutter", "Time"),           info<Reverser> ("revers", "Reverser", "Time"),        info<TapeStop> ("tape", "Tape Stop", "Time"),
        info<Gain> ("gain", "Gain", "Utility"),                 info<Stereo> ("stereo", "Stereo", "Utility") };
    return list;
}

Fx* makeClassicPitch() { return new PitchShift(); }
Fx* makeChorus26() { return new Chorus(); } Fx* makeFlanger26() { return new Flanger(); } Fx* makePhaser26() { return new Phaser(); } Fx* makeTransient26() { return new Transient(); }

Module::Ptr createInternalModule (const juce::String& type)
{
    for (auto& i : getModuleRegistry()) if (i.type == type) return i.create();
    return nullptr;
}

juce::String getModuleCategory (const juce::String& type)
{
    for (auto& i : getModuleRegistry()) if (i.type == type) return i.category;
    return "VST3";
}
