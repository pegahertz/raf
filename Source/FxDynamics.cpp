#include "Loudness.h"
#include "FxBase.h"
#include "ValueText.h"
#include "LiveTap.h"
#include "SmoothOtt.h"

#ifdef _MSC_VER
 #define RAF_APART __declspec(noinline)      // keeps new code out of the older loops, whose sound has to stay the same bit for bit
#else
 #define RAF_APART __attribute__((noinline))
#endif

using namespace dsp;

namespace
{
//============================================================================== DYNAMICS
// Three separate circuits, three separate envelopes:
//   Clean : feed-forward VCA. The reduction falls and recovers in dB through one pole (the same maths since 1.0)
//   FET   : feedback (1176). The detector listens to its own output and charges a capacitor within microseconds; the further the sound overshoots, the faster it grabs.
//           Recovers quickly from short peaks, slowly from long reduction. Adds a little third harmonic along with the reduction
//   Opto  : a light cell listening to RMS (LA-2A, T4B). Wide knee; two-stage release: half within 60 ms, the rest over seconds. A cell pressed for long takes longer to recover
struct Compressor : Fx
{
    enum { mode, thr, ratio, att, rel, knee, gain, sc, hpf, mixp }; enum { clean, fet, opto };
    bool canHearSide() const override { return true; }
    LiveTap* live() override { return &tap; }
    float gr = 0, quick = 0, slow = 0, heat = 0, power = 0; int last = 0; bool cutting = false; Ramp rMk; SvfCoef hp; SvfState hs[2][2]; LiveTap tap;

    struct Span { float lo, hi; float at (float n) const { return lo * std::pow (hi / lo, n); } float back (double ms) const { return (float) (std::log (juce::jlimit ((double) lo, (double) hi, ms) / lo) / std::log ((double) hi / lo)); } };
    static Span span (int param, int m)
    {
        static const Span a[3] { { 0.05f, 200 }, { 0.02f, 0.8f }, { 2, 50 } }, r[3] { { 5, 2000 }, { 50, 1100 }, { 500, 5000 } };
        return (param == att ? a : r)[juce::jlimit (0, 2, m)];
    }
    float ms (int param, int m) const { return span (param, m).at (params.getObjectPointerUnchecked (param)->eff); }

    // The same Attack and Release knob position maps to each circuit's own range
    ParamDef time (ParamDef d, int param)
    {
        auto now = [this] { auto* p = params.getObjectPointerUnchecked (mode); return (int) p->def.toValue (p->base.load()); };
        d.textFn = [now, param] (float n)
        {
            const float t = span (param, now()).at (juce::jlimit (0.0f, 1.0f, n)); if (t < 1 && now() == fet) return juce::String (juce::roundToInt (t * 1000)) + tr (" \xc2\xb5s");
            return t >= 1000 ? juce::String (t / 1000, 2) + " s" : fixedText (t, t < 10 ? 2 : 0) + " ms";
        };
        d.parseFn = [now, param] (const juce::String& text) -> std::optional<float>
        {
            const auto s = ValueText::clean (text); const auto q = ValueText::quantity (text); if (! q) return {}; double t = q->value; const bool micro = s.endsWith ("us") || s.endsWith (tr ("\xc2\xb5s")) || s.endsWith (tr ("\xce\xbcs"));
            if (micro || (q->unit == ValueText::Unit::none && param == att && now() == fet && t >= 1)) t *= 0.001; else if (q->unit != ValueText::Unit::none && q->unit != ValueText::Unit::ms) return {}; return span (param, now()).back (t);
        };
        return d;
    }

    Compressor()
    {
        auto m = P::choice ("mode", "Mode", { "Clean", "FET", "Opto" }, 0); m.choiceHints = { "Clean: transparent VCA", "FET: 1176 style, microsecond attack, bite", "Opto: LA-2A style, soft knee, two-stage release" }; add (m);
        add (P::lin ("thr", "Threshold", -60, 0, -18, "dB")); add (P::log ("ratio", "Ratio", 1, 30, 4, ":1")); add (time (P::log ("att", "Attack", 0.05f, 200, 8, "ms"), att)); add (time (P::log ("rel", "Release", 5, 2000, 120, "ms"), rel));
        add (P::lin ("knee", "Knee", 0, 24, 6, "dB")); add (P::lin ("gain", "Makeup", -12, 36, 0, "dB")); add (P::toggle ("sc", "Sidechain", false));
        auto h = P::log ("hpf", "SC HPF", 20, 300, 20, "Hz"); h.textFn = [] (float n) { if (n <= 0.001f) return juce::String ("Off"); const float f = Span { 20, 300 }.at (n); return fixedText (f, f < 100 ? 1 : 0) + " Hz"; };
        h.parseFn = [] (const juce::String& text) -> std::optional<float> { if (ValueText::clean (text) == "off") return 0.0f; const auto q = ValueText::quantity (text); if (! q || (q->unit != ValueText::Unit::none && q->unit != ValueText::Unit::hz)) return {}; return Span { 20, 300 }.back (q->value); }; add (h);
        add (P::pct ("mix", "Mix", 1));
    }
    void clear() override { gr = quick = slow = heat = power = 0; rMk.reset(); hp.reset(); for (auto& c : hs) for (auto& s : c) s.reset(); }

    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const int m = ch (mode); if (m != last) { if (last == opto) gr = quick + slow; quick = gr; slow = heat = 0; last = m; }      // on a mode change the current reduction is handed to the new circuit
        const float T = v (thr), sl = 1 - 1 / v (ratio), K = juce::jmax (0.01f, v (knee)); rMk.to (v (gain), n); wet.to (v (mixp), n);
        const bool watched = tap.wanted(); const float before = watched ? LiveTap::peak (l, r, n) : 0; float top = 0, det[kChunk]; listen (l, r, n, ci, det);

        if (m == clean)
        {
            const float a = timeCoef (ms (att, clean), sr), re = timeCoef (ms (rel, clean), sr);
            for (int i = 0; i < n; ++i)
            {
                const float o = toDb (det[i]) - T, t = o <= -K / 2 ? 0 : o >= K / 2 ? o * sl : sl * (o + K / 2) * (o + K / 2) / (2 * K); gr += (t - gr) * (t > gr ? a : re); top = juce::jmax (top, gr);
                const float g = std::pow (10.0f, (rMk.next() - gr) * 0.05f), w = wet.next(); l[i] = dsp::mix (l[i], l[i] * g, w); r[i] = dsp::mix (r[i], r[i] * g, w);
            }
        }
        else if (m == fet) top = runFet (l, r, n, det, T, v (ratio), K);
        else top = runOpto (l, r, n, det, T, sl, K);
        if (watched) tap.add (before, LiveTap::peak (l, r, n), top, n, sr);
    }

    // What the detector hears: input or sidechain, with the lows cut if asked (24 dB/oct)
    void listen (const float* l, const float* r, int n, const ChunkInfo& ci, float* det)
    {
        const bool side = on (sc); const float *a = side ? ci.sideL : l, *b = side ? ci.sideR : r; if (a == nullptr) { std::fill (det, det + n, 0.0f); return; }
        if (params.getObjectPointerUnchecked (hpf)->eff <= 0.001f) { cutting = false; for (int i = 0; i < n; ++i) det[i] = juce::jmax (std::abs (a[i]), std::abs (b[i])); return; }
        if (! cutting) { cutting = true; hp.reset(); for (auto& c : hs) for (auto& s : c) s.reset(); } hp.to (v (hpf), 0.7071f, sr, n);
        for (int i = 0; i < n; ++i) { hp.next(); float x[2] { a[i], b[i] }; for (int c = 0; c < 2; ++c) for (auto& s : hs[c]) { s.tick (hp, x[c]); x[c] = s.hp; } det[i] = juce::jmax (std::abs (x[0]), std::abs (x[1])); }
    }

    float runFet (float* l, float* r, int n, const float* det, float T, float R, float K)
    {
        constexpr float neper = 0.11512925f; const float c = juce::jmax (1.0e-6f, R - 1), h = juce::jmax (0.01f, K * 0.25f * neper), unit = std::pow (10.0f, -T * 0.05f), warm = timeCoef (500, sr), cool = timeCoef (400, sr);
        const float charge = 1000.0f / (5 * ms (att, fet) * (float) sr);      // the loop speeds up charging: with this scale the reduction settles in the time the knob shows at medium level
        auto soft  = [h] (float u) { return u <= -h ? 0.0f : u >= h ? u : (u + h) * (u + h) / (4 * h); };
        auto slope = [h] (float u) { return u <= -h ? 0.0f : u >= h ? 1.0f : (u + h) / (2 * h); };
        auto unsoft = [h] (float y) { return y >= h ? y : 2 * std::sqrt (h * juce::jmax (0.0f, y)) - h; };
        float top = 0, k = gr * neper, fall = timeCoef (ms (rel, fet) * (0.25f + 0.75f * heat), sr);
        for (int i = 0; i < n; ++i)
        {
            // The capacitor charges towards the peak of the REDUCED sound; the new reduction lowers that peak at the same moment. The equation is solved implicitly: stable even with a 20 us attack at 48 kHz
            const float x = det[i] * unit, u0 = juce::jmin (40.0f, unsoft (k / c)), v0 = std::exp (u0), y = x * std::exp (-k);
            if (y > v0)
            {
                float lo = u0, hi = std::log ((v0 + charge * y) / (1 + charge)), u = 0.5f * (lo + hi);
                for (int j = 0; j < 6 && hi - lo > 1.0e-4f; ++j)
                {
                    const float e = std::exp (u) * (1 + charge), q = charge * x * std::exp (-c * soft (u)), f = e - v0 - q; (f > 0 ? hi : lo) = u;
                    const float next = u - f / (e + q * c * slope (u)); u = next > lo && next < hi ? next : 0.5f * (lo + hi);
                }
                k = juce::jmax (k, c * soft (u));
            }
            else k -= k * fall;
            const float cut = k / neper, aim = cut / (cut + 4); heat += (aim - heat) * (aim > heat ? warm : cool); top = juce::jmax (top, cut);
            const float g = std::exp (-k), mk = std::pow (10.0f, rMk.next() * 0.05f), w = wet.next(), amount = 0.2f * juce::jmin (1.0f, cut / 12);
            auto colour = [amount] (float s) { const float s2 = s * s; return s - amount * s * s2 / (1 + s2); };
            l[i] = dsp::mix (l[i], colour (l[i] * g) * mk, w); r[i] = dsp::mix (r[i], colour (r[i] * g) * mk, w);
        }
        gr = k / neper; return top;
    }

    float runOpto (float* l, float* r, int n, const float* det, float T, float sl, float K)
    {
        const float a = timeCoef (ms (att, opto), sr), mean = timeCoef (5, sr), fast = timeCoef (25, sr), tail = timeCoef (0.5f * ms (rel, opto) * (0.3f + 0.7f * heat), sr), fill = timeCoef (180, sr), warm = timeCoef (1500, sr), cool = timeCoef (5000, sr), W = K + 14; float top = 0;
        for (int i = 0; i < n; ++i)
        {
            power += (det[i] * det[i] - power) * mean; const float o = 10 * std::log10 (2 * power + 1.0e-12f) - T, t = o <= -W / 2 ? 0 : o >= W / 2 ? o * sl : sl * (o + W / 2) * (o + W / 2) / (2 * W);
            if (const float sum = quick + slow; t > sum) quick += (t - sum) * a;
            else { quick += juce::jmin (0.0f, juce::jmax (0.0f, t - slow) - quick) * fast; if (slow > t) slow += (t - slow) * tail; }
            if (t > slow) if (const float d = 0.45f * (quick + slow) - slow; d > 0) { slow += d * fill; quick -= d * fill; }      // the longer the light stays on, the more of the reduction moves to the slow cell
            gr = quick + slow; top = juce::jmax (top, gr); const float aim = gr / (gr + 6); heat += (aim - heat) * (aim > heat ? warm : cool);
            const float g = std::pow (10.0f, (rMk.next() - gr) * 0.05f), w = wet.next(); l[i] = dsp::mix (l[i], l[i] * g, w); r[i] = dsp::mix (r[i], r[i] * g, w);
        }
        return top;
    }
};

// Multiband OTT, "Clean Upward": the level is followed on a linear scale, the boost is earned slowly and given back at once.
// Playback can start on a loud note without a spike. The gain curve itself is the one the older dB-domain follower uses; that one settles
// a little below the peak, so both levels read here are trimmed to match it.
struct CleanBand
{
    struct Rates { float attack, release, snap, rise, fall; };
    float slow = 0, fast = 0, boost = 0, body = 0;      // slow drives downward compression, fast drives the boost; body opens the make-up gain after silence
    static float amp (float d) { return std::pow (10.0f, d * 0.05f); }
    void take (float level) { slow = fast = amp (level); boost = 0; body = juce::jlimit (0.0f, 1.0f, (level + 78) / 18); }

    // Gain in dB on top of the static make-up
    float tick (float p, float downAt, float upAt, float up, float dn, const Rates& t)
    {
        slow += (p - slow) * (p > slow ? t.attack : t.release); fast += (p - fast) * (p > fast ? t.snap : t.release);
        const float e = toDb (juce::jmax (1.0e-5f, fast)) - 1.7f, open = juce::jlimit (0.0f, 1.0f, (e + 78) / 18), want = e < upAt ? juce::jmin (30.0f, (upAt - e) * 0.75f) * up * open : 0.0f;
        boost += (want - boost) * (want > boost ? t.rise : t.fall); body += (open - body) * (open > body ? t.rise : t.fall);
        if (boost > 0.01f) boost = juce::jmin (boost, juce::jmax (0.0f, upAt + 6 - toDb (p)));      // no boosted sample may leave the range upward compression aims for
        const float s = toDb (juce::jmax (1.0e-5f, slow)) - 1.2f; return (s > downAt ? (downAt - s) * 0.95f * dn : 0.0f) + boost + 6 * dn * (body - 1);
    }
};

struct Multiband : Fx
{
    using LR = juce::dsp::LinkwitzRileyFilter<float>; LR x1, x2, ap, y1, y2, yp; float env[3] {}; Ramp rDep, rUp, rDn, rOg[3], agR; AutoGain ag; enum { smooth = 10 };
    // A splitter whose cut frequencies glide per sample: no stepping noise in a fast LFO sweep. Projects older than 2.4 open with the old splitter (smooth off) and play bit for bit the same
    dsp::Crossover split; float part[3][2][kChunk] {}, trail[2][kChunk] {}, was[2] {};
    // If the splitter changes while playing, the new one warms up in the background for 50 ms, then takes over in ~10 ms: upward compression must not blow up the start-up pulse of an empty filter
    float share = -1, from = 1; bool ready = false, moving = false, fine = true, plain = false; int lead = 0;      // share: share of the smooth splitter; fine / plain: which ones run in this chunk
    void begin (const float* l, const float* r, int n)      // once per chunk: called by reference while Delta is on, otherwise by process
    {
        if (ready) return; ready = true; const float to = on (smooth) ? 1.0f : 0.0f; if (share < 0) share = to;
        if (! moving && ! juce::exactlyEqual (to, share)) { moving = true; lead = juce::roundToInt (0.05 * sr); if (to > 0) split.reset(); else for (auto* f : { &x1, &x2, &ap, &y1, &y2, &yp }) f->reset(); }
        from = share; if (moving) { if (lead > 0) lead -= n; else share = juce::jlimit (0.0f, 1.0f, share + (to > share ? 1.0f : -1.0f) * (float) n / 480.0f); }
        const bool both = moving || ! juce::exactlyEqual (from, share); fine = both || share > 0; plain = both || share <= 0; if (lead <= 0 && juce::exactlyEqual (share, to)) moving = false;
        if (fine) divide (l, r, n); if (plain) { x1.setCutoffFrequency (v (7)); x2.setCutoffFrequency (v (8)); ap.setCutoffFrequency (v (8)); }
    }
    float blend (int i, int n) const { return dsp::fade (from + (share - from) * (float) (i + 1) / (float) n); }
    void divide (const float* l, const float* r, int n)
    {
        const float aim[2] { v (7), v (8) }; std::copy (l, l + n, trail[0]); std::copy (r, r + n, trail[1]); if (! split.primed) { was[0] = aim[0]; was[1] = aim[1]; }
        const int step = juce::exactlyEqual (aim[0], was[0]) && juce::exactlyEqual (aim[1], was[1]) ? n : 4;      // while the cut moves its target also advances every 4 samples: no kink even in the slope
        for (int o = 0; o < n; o += step)
        {
            const int k = juce::jmin (step, n - o); const float x = (float) (o + k) / (float) n, hz[3] { dsp::mix (was[0], aim[0], x), dsp::mix (was[1], aim[1], x), 0 };
            float *a[3] { part[0][0] + o, part[1][0] + o, part[2][0] + o }, *b[3] { part[0][1] + o, part[1][1] + o, part[2][1] + o }; split.process (3, hz, sr, l + o, r + o, a, b, trail[0] + o, trail[1] + o, k);
        }
        was[0] = aim[0]; was[1] = aim[1];
    }
    Multiband()
    {
        add (P::pct ("depth", "Depth", 0.6f)); add (P::lin ("time", "Time", 0.1f, 4, 1, "x")); add (P::pct ("up", "Upward", 1)); add (P::pct ("down", "Downward", 1));
        add (P::lin ("lg", "Low", -24, 24, 0, "dB")); add (P::lin ("mg", "Mid", -24, 24, 0, "dB")); add (P::lin ("hg", "High", -24, 24, 0, "dB")); add (P::log ("f1", "Low X", 40, 600, 100, "Hz")); add (P::log ("f2", "High X", 1000, 10000, 2500, "Hz")); add (P::toggle ("ag", "Auto Gain", false)); add (P::toggle ("smooth", "Smooth X-Over", true).fixed().hide()); add (P::toggle ("linenv", "Clean Upward", true).fixed().hide());
        add (P::toggle ("safe", "Smooth Gain", true).fixed().hide());
    }
    // Since 2.6 (SmoothOtt.h). Projects made before open with it off
    enum { safe = 12 }; SmoothOtt next[3]; bool ran = false;
    RAF_APART void processSmooth (float* l, float* r, int n)
    {
        const bool match = on (9) || ag.gain() != 1.0f; float dl[kChunk], dr[kChunk]; if (match) { std::copy (l, l + n, dl); std::copy (r, r + n, dr); }
        if (! ran) { ran = true; if (cleanShare >= 0) for (int k = 0; k < 3; ++k) next[k].take (cleanShare >= 1 ? juce::jmax (-80.0f, toDb (clean[k].slow)) : env[k]); }      // switched on while playing: the level carries on, the rack's declicker takes the step
        begin (l, r, n); ready = false; float b[3][2][kChunk];
        if (! plain) for (int k = 0; k < 3; ++k) for (int c = 0; c < 2; ++c) std::copy_n (part[k][c], n, b[k][c]);
        else for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c)
        {
            float lo, rest, mid, hi; x1.processSample (c, (c ? r : l)[i], lo, rest); x2.processSample (c, rest, mid, hi); b[0][c][i] = ap.processSample (c, lo); b[1][c][i] = mid; b[2][c][i] = hi;
            if (fine) for (int k = 0; k < 3; ++k) b[k][c][i] = dsp::mix (b[k][c][i], part[k][c][i], blend (i, n));
        }
        float dep[kChunk], up[kChunk], dn[kChunk], og[3][kChunk]; rDep.to (v (0), n); rUp.to (v (2), n); rDn.to (v (3), n); for (int k = 0; k < 3; ++k) rOg[k].to (v (4 + k), n);
        for (int i = 0; i < n; ++i) { dep[i] = rDep.next(); up[i] = rUp.next(); dn[i] = rDn.next(); for (int k = 0; k < 3; ++k) og[k][i] = rOg[k].next(); }

        static const float dT[3] { -26, -28, -30 }, uT[3] { -36, -38, -40 }, at[3] { 40, 22, 12 }, rl[3] { 220, 160, 100 }; const SmoothOtt::Common common (sr); std::fill_n (l, n, 0.0f); std::fill_n (r, n, 0.0f);
        for (int k = 0; k < 3; ++k)
        {
            next[k].process (b[k][0], b[k][1], n, { dT[k], uT[k], timeCoef (at[k] * v (1), sr), timeCoef (rl[k] * v (1), sr) }, { dep, up, dn, og[k] }, common);
            for (int i = 0; i < n; ++i) { l[i] += b[k][0][i]; r[i] += b[k][1][i]; }
        }
        if (match) { agR.to (ag.update (dl, dr, l, r, n, on (9)), n); for (int i = 0; i < n; ++i) { const float g = agR.next(); l[i] *= g; r[i] *= g; } } else agR.set (1);
    }
    CleanBand clean[3]; float cleanShare = -1;      // share of the clean follower; projects made before 2.5 open with it off and sound as they did
    void init() override { ag.prepare (sr); const juce::dsp::ProcessSpec s { sr, kChunk, 2 }; for (auto* f : { &x1, &x2, &ap, &y1, &y2, &yp }) f->prepare (s); ap.setType (juce::dsp::LinkwitzRileyFilterType::allpass); yp.setType (juce::dsp::LinkwitzRileyFilterType::allpass); }
    // Delta: splitting and re-summing the bands turns the phase; the comparison goes through the same filters, so only the dynamics remain
    void clearReference() override { y1.reset(); y2.reset(); yp.reset(); }
    void reference (const float* l, const float* r, float* dl, float* dr, int n, const ChunkInfo&) override
    {
        begin (l, r, n); if (! plain) { std::copy_n (trail[0], n, dl); std::copy_n (trail[1], n, dr); return; }      // process uses the same bands: Delta lines up exactly during a sweep too
        y1.setCutoffFrequency (v (7)); y2.setCutoffFrequency (v (8)); yp.setCutoffFrequency (v (8));
        for (int i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) { float lo, rest, mid, hi; y1.processSample (c, (c ? r : l)[i], lo, rest); y2.processSample (c, rest, mid, hi); (c ? dr : dl)[i] = yp.processSample (c, lo) + mid + hi; }
        if (fine) for (int i = 0; i < n; ++i) { const float w = blend (i, n); dl[i] = dsp::mix (dl[i], trail[0][i], w); dr[i] = dsp::mix (dr[i], trail[1][i], w); }
    }
    void clear() override { split.reset(); ready = moving = false; share = -1; lead = 0; x1.reset(); x2.reset(); ap.reset(); for (auto* x : { &rDep, &rUp, &rDn, &rOg[0], &rOg[1], &rOg[2], &agR }) x->reset(); ag.reset(); env[0] = env[1] = env[2] = -60; for (auto& b : clean) b = CleanBand(); cleanShare = -1; for (auto& b : next) b.reset(); ran = false; }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        if (on (safe)) { processSmooth (l, r, n); return; } if (ran) { ran = false; cleanShare = on (11) ? 1.0f : 0.0f; for (int k = 0; k < 3; ++k) { env[k] = juce::jmax (-80.0f, next[k].levelDb()); clean[k].take (env[k]); } }
        const bool match = on (9) || ag.gain() != 1.0f; float dl[kChunk], dr[kChunk]; if (match) { std::copy (l, l + n, dl); std::copy (r, r + n, dr); }
        static const float dT[3] { -26, -28, -30 }, uT[3] { -36, -38, -40 }, at[3] { 40, 22, 12 }, rl[3] { 220, 160, 100 };
        begin (l, r, n); ready = false; rDep.to (v (0), n); rUp.to (v (2), n); rDn.to (v (3), n); float a[3], re[3];
        for (int k = 0; k < 3; ++k) { a[k] = timeCoef (at[k] * v (1), sr); re[k] = timeCoef (rl[k] * v (1), sr); rOg[k].to (v (4 + k), n); }
        // The switch may be flipped while playing: both followers run for 20 ms and the gain glides over
        const float to = on (11) ? 1.0f : 0.0f; if (cleanShare < 0) cleanShare = to; const float from2 = cleanShare; cleanShare = to > from2 ? juce::jmin (to, from2 + (float) (n / (0.02 * sr))) : juce::jmax (to, from2 - (float) (n / (0.02 * sr)));
        if (from2 <= 0 && cleanShare > 0) for (int k = 0; k < 3; ++k) clean[k].take (env[k]); if (from2 >= 1 && cleanShare < 1) for (int k = 0; k < 3; ++k) env[k] = juce::jmax (-80.0f, toDb (clean[k].slow));
        const bool runClean = from2 > 0 || cleanShare > 0, runOld = from2 < 1 || cleanShare < 1; const float snap = timeCoef (0.5f, sr), rise = timeCoef (40, sr), fall = timeCoef (3, sr);
        for (int i = 0; i < n; ++i)
        {
            float b[3][2]; if (! plain) for (int k = 0; k < 3; ++k) { b[k][0] = part[k][0][i]; b[k][1] = part[k][1][i]; } else for (int c = 0; c < 2; ++c) { float lo, rest, mid, hi; x1.processSample (c, (c ? r : l)[i], lo, rest); x2.processSample (c, rest, mid, hi); b[0][c] = ap.processSample (c, lo); b[1][c] = mid; b[2][c] = hi; }
            if (plain && fine) { const float w = blend (i, n); for (int k = 0; k < 3; ++k) for (int c = 0; c < 2; ++c) b[k][c] = dsp::mix (b[k][c], part[k][c][i], w); }
            float o[2] {}; const float dep = rDep.next(), up = rUp.next(), dn = rDn.next();
            for (int k = 0; k < 3; ++k)
            {
                const float og = rOg[k].next(), top = juce::jmax (std::abs (b[k][0]), std::abs (b[k][1])); float g = 0;
                if (runOld)
                {
                    const float x = juce::jmax (-80.0f, toDb (top)); env[k] += (x - env[k]) * (x > env[k] ? a[k] : re[k]);
                    if (env[k] > dT[k]) g -= (env[k] - dT[k]) * 0.95f * dn; else if (env[k] < uT[k]) g += juce::jmin (30.0f, (uT[k] - env[k]) * 0.75f) * up * juce::jlimit (0.0f, 1.0f, (env[k] + 78) / 18);
                }
                if (runClean) { const float c = clean[k].tick (top, dT[k], uT[k], up, dn, { a[k], re[k], snap, rise, fall }); g = runOld ? dsp::mix (g, c, from2 + (cleanShare - from2) * (float) (i + 1) / (float) n) : c; }
                g = std::pow (10.0f, ((g + 6 * dn) * dep + og) * 0.05f); o[0] += b[k][0] * g; o[1] += b[k][1] * g;
            }
            l[i] = o[0]; r[i] = o[1];
        }
        if (match) { agR.to (ag.update (dl, dr, l, r, n, on (9)), n); for (int i = 0; i < n; ++i) { const float g = agR.next(); l[i] *= g; r[i] *= g; } } else agR.set (1);
    }
};

struct Limiter : Fx
{
    static constexpr int L = 64; DelayComp dl, late; float q[L] {}, box[L] {}, st = 1, sum = L; int w = 0; Ramp in; OnePole dc[2], rdc[2]; LiveTap tap;
    LiveTap* live() override { return &tap; }
    // Delta: the DC filter at the input is applied to the clean sound as well; only the reduction remains
    void clearReference() override { late.reset(); rdc[0] = dc[0]; rdc[1] = dc[1]; }
    float dcHz() const override { return 5; }
    void reference (const float* l, const float* r, float* a, float* b, int n, const ChunkInfo&) override { rdc[0].setHz (5, sr); rdc[1].setHz (5, sr); for (int i = 0; i < n; ++i) { a[i] = rdc[0].hp (l[i]); b[i] = rdc[1].hp (r[i]); } late.process (a, b, n); }
    Limiter() { add (P::lin ("gain", "Gain", 0, 36, 0, "dB")); add (P::lin ("ceil", "Ceiling", -24, 0, -0.3f, "dB")); add (P::log ("rel", "Release", 1, 1000, 60, "ms")); }
    void init() override { dl.setLength (L - 1); late.setLength (L - 1); }
    int latency() const override { return L - 1; }
    bool dcFree() const override { return true; }
    void clear() override { dl.reset(); std::fill (q, q + L, 1.0f); std::fill (box, box + L, 1.0f); st = 1; sum = L; w = 0; in.reset(); dc[0].reset(); dc[1].reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float c = db (v (1)), re = timeCoef (v (2), sr); in.to (db (v (0)), n); float g[kChunk]; dc[0].setHz (5, sr); dc[1].setHz (5, sr); const bool watched = tap.wanted(); float before = 0, low = 1;
        for (int i = 0; i < n; ++i)
        {
            const float k = in.next(); l[i] = dc[0].hp (l[i]) * k; r[i] = dc[1].hp (r[i]) * k; const float p = juce::jmax (std::abs (l[i]), std::abs (r[i])); q[w] = p > c ? c / p : 1.0f;
            float m = 1; for (float x : q) m = juce::jmin (m, x);
            st = juce::jmin (m, st + (1 - st) * re); box[w] = st; w = (w + 1) % L; sum = 0; for (float x : box) sum += x; g[i] = sum / L;
        }
        if (watched) { before = LiveTap::peak (l, r, n); for (int i = 0; i < n; ++i) low = juce::jmin (low, g[i]); }
        dl.process (l, r, n); for (int i = 0; i < n; ++i) { l[i] = juce::jlimit (-c, c, l[i] * g[i]); r[i] = juce::jlimit (-c, c, r[i] * g[i]); }
        if (watched) tap.add (before, LiveTap::peak (l, r, n), -toDb (low), n, sr);
    }
};
} // namespace

Module* makeCompressor() { return new Compressor(); }
Module* makeMultiband()  { return new Multiband(); }
Module* makeLimiter()    { return new Limiter(); }
