#include "FxBase.h"

using namespace dsp;

// The read position of a very short delay line is vibrated at audio rate (phase modulation): sidebands form around every frequency.
// The vibrating signal: a pure sine, band-passed noise, or two independent noises, one per channel.
namespace
{
struct Erosion : Fx
{
    enum { mode, freq, width, amount, mixp }; enum { sine, noise, wide };
    static constexpr float deepest = 0.0006f;      // Half width of the vibration at Amount 100% (seconds): phase index 3.8 at 1 kHz

    // The clean and the vibrating read share the same mean delay, so Mix in the middle does not comb-filter. As Mix goes to 0 so does the delay
    struct Path
    {
        DelayLine d[2]; Ramp dep, wet;
        void clear() { for (auto& x : d) x.reset(); dep.reset(); wet.reset(); }
        void to (float depth, float mix, int n) { dep.to (depth, n); wet.to (mix, n); }
        void next (float& depth, float& base, float& dry, float& w) { depth = juce::jmax (0.0f, dep.next()); w = wet.next(); base = depth + juce::jmin (depth, 1.0f); dry = base * juce::jlimit (0.0f, 1.0f, 4 * w); }
    };
    Path main, clean; SvfCoef band; SvfState bp[2]; Rng rng[2]; Ramp inc, level, sineW, wideW; float ph = 0, sineNow = 0, wideNow = 0; bool fresh = true;

    Erosion()
    {
        add (P::choice ("mode", "Mode", { "Sine", "Noise", "Wide Noise" }, noise)); add (P::log ("freq", "Freq", 20, 18000, 3000, "Hz")); add (P::log ("width", "Width", 0.2f, 10, 1, "Q").condAny ("mode", { noise, wide }));
        add (P::pct ("amt", "Amount", 0.35f)); add (P::pct ("mix", "Mix", 1));
    }
    void init() override { const int most = (int) (sr * deepest * 2) + 8; for (auto* p : { &main, &clean }) for (auto& x : p->d) x.prepare (most); }
    void clear() override { main.clear(); clean.clear(); band.reset(); for (auto& x : bp) x.reset(); rng[0].s = 0x9E3779B9u; rng[1].s = 0x3C6EF372u; for (auto* x : { &inc, &level, &sineW, &wideW }) x->reset(); ph = 0; fresh = true; }

    // At 0 the last written sample comes back as is. The first sample interval has no "future" sample; the end-point parabola takes its place
    static float read (const DelayLine& b, float d)
    {
        if (d >= 1) return b.cubic (d); if (d <= 0) return b.at (0);
        const float y0 = b.at (0), y1 = b.at (1), y2 = b.at (2), ym = 3 * (y0 - y1) + y2, c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2 * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1); return ((c3 * d + c2) * d + c1) * d + y0;
    }
    static float bound (float x) { x = juce::jlimit (-3.0f, 3.0f, x); return x * (27 + x * x) / (27 + 9 * x * x); }      // always -1..1: the read position cannot leave the line
    float depth() const { return v (amount) * v (amount) * deepest * (float) sr; }

    // Delta: the clean sound is read with the same mean delay, only the erosion remains
    void clearReference() override { for (int c = 0; c < 2; ++c) clean.d[c] = main.d[c]; clean.dep = main.dep; clean.wet = main.wet; }
    void reference (const float* l, const float* r, float* dl, float* dr, int n, const ChunkInfo&) override
    {
        clean.to (depth(), v (mixp), n); float dep, base, dry, w;
        for (int i = 0; i < n; ++i) { clean.d[0].push (l[i]); clean.d[1].push (r[i]); clean.next (dep, base, dry, w); const float at = dry + (base - dry) * w; dl[i] = read (clean.d[0], at); dr[i] = read (clean.d[1], at); }
        clean.dep.set (depth()); clean.wet.set (v (mixp));
    }

    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float deep = depth(), mix = v (mixp); if (deep <= 0 && main.dep.cur <= 0) { for (int i = 0; i < n; ++i) { main.d[0].push (l[i]); main.d[1].push (r[i]); } main.dep.set (0); main.wet.set (mix); return; }      // Amount 0: the sound is untouched
        const int m = ch (mode); const float hz = juce::jmin (v (freq), (float) sr * 0.47f), q = v (width), slow = 1 - std::exp (-(float) n / (0.008f * (float) sr)), toSine = m == sine ? 1.0f : 0.0f, toWide = m == wide ? 1.0f : 0.0f;
        sineNow = fresh ? toSine : sineNow + (toSine - sineNow) * slow; wideNow = fresh ? toWide : wideNow + (toWide - wideNow) * slow; fresh = false; if (std::abs (toSine - sineNow) < 0.001f) sineNow = toSine; if (std::abs (toWide - wideNow) < 0.001f) wideNow = toWide;
        const float g = tanHz (hz, sr), k = 1 / q, sigma = std::sqrt (g * k / (1 + g * k + g * g) / 3); const bool hiss = sineNow < 1 || sineW.cur < 1;      // sigma: RMS of the filtered noise; Freq and Width do not change the strength
        main.to (deep, mix, n); inc.to (hz / (float) sr, n); band.to (hz, q, sr, n); level.to (0.6f * k / sigma, n); sineW.to (sineNow, n); wideW.to (wideNow, n);
        for (int i = 0; i < n; ++i)
        {
            main.d[0].push (l[i]); main.d[1].push (r[i]); float dep, base, dry, w; main.next (dep, base, dry, w); const float ws = sineW.next(), ww = wideW.next(), gain = level.next(); band.next();
            ph += inc.next(); ph -= std::floor (ph); float a = std::sin (twoPi * ph), b = a;
            if (hiss) { bp[0].tick (band, rng[0].bip()); bp[1].tick (band, rng[1].bip()); const float x = bound (bp[0].bp * gain), y = x + (bound (bp[1].bp * gain) - x) * ww, s = a; a = x + (s - x) * ws; b = y + (s - y) * ws; }
            l[i] = dsp::mix (read (main.d[0], dry), read (main.d[0], base + dep * a), w); r[i] = dsp::mix (read (main.d[1], dry), read (main.d[1], base + dep * b), w);
        }
        main.dep.set (deep); main.wet.set (mix);
    }
};
} // namespace

Module* makeErosion() { return new Erosion(); }
