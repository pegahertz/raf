#pragma once
#include "Core.h"

namespace dsp
{
constexpr float pi = juce::MathConstants<float>::pi, twoPi = juce::MathConstants<float>::twoPi;

inline float db (float d) { return d <= -59.9f ? 0.0f : std::pow (10.0f, d * 0.05f); }
inline float toDb (float g) { return 20.0f * std::log10 (juce::jmax (1.0e-6f, g)); }
inline float mix (float a, float b, float t) { return a + (b - a) * t; }
inline float softClip (float x) { return std::tanh (x); }
inline float hann (float p) { return 0.5f - 0.5f * std::cos (twoPi * p); }

// Linear ramp across a chunk: smooths knob and modulation steps
struct Ramp
{
    float cur = 0, step = 0; bool first = true;
    void to (float target, int n) { if (first) { cur = target; first = false; } step = (target - cur) / (float) n; }
    float next() { return cur += step; }
    void set (float v) { cur = v; first = false; }
    void reset() { first = true; }
};

struct Rng
{
    juce::uint32 s = 0x9E3779B9u;
    float uni() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s >> 8) * (1.0f / 16777216.0f); }
    float bip() { return uni() * 2.0f - 1.0f; }
};

struct OnePole
{
    float a = 1, z = 0;
    void setHz (float hz, double sr) { a = 1.0f - std::exp (-twoPi * juce::jmin (hz, (float) sr * 0.49f) / (float) sr); }
    float lp (float x) { return z += a * (x - z); }
    float hp (float x) { return x - lp (x); }
    void reset() { z = 0; }
};

inline float timeCoef (float ms, double sr) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.01f, ms) * 0.001f * (float) sr)); }

// TPT state variable filter (Simper)
struct Svf
{
    float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0, lp = 0, bp = 0, hp = 0;
    void set (float hz, float q, double sr)
    {
        g = std::tan (pi * juce::jlimit (10.0f, (float) sr * 0.47f, hz) / (float) sr);
        k = 1.0f / juce::jmax (0.05f, q);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void copyCoefs (const Svf& o) { g = o.g; k = o.k; a1 = o.a1; a2 = o.a2; a3 = o.a3; }
    void tick (float x)
    {
        const float v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    void reset() { s1 = s2 = lp = bp = hp = 0; }
};

inline float tanHz (float hz, double sr) { return std::tan (pi * juce::jlimit (10.0f, (float) sr * 0.47f, hz) / (float) sr); }

// The same SVF with coefficients gliding per sample; coefficients are shared between channels, state is not
struct SvfCoef
{
    Ramp rg, rk; float g = 0, k = 1, a1 = 1, a2 = 0, a3 = 0;
    void to (float hz, float q, double sr, int n) { rg.to (tanHz (hz, sr), n); rk.to (1.0f / juce::jmax (0.05f, q), n); }
    void set (float G, float K) { g = G; k = K; a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    void next() { set (rg.next(), rk.next()); }
    void reset() { rg.reset(); rk.reset(); }
};
struct SvfState
{
    float s1 = 0, s2 = 0, lp = 0, bp = 0, hp = 0;
    void tick (const SvfCoef& c, float x) { const float v3 = x - s2, v1 = c.a1 * s1 + c.a2 * v3, v2 = s2 + c.a2 * s1 + c.a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; lp = v2; bp = v1; hp = x - c.k * v1 - v2; }
    void reset() { *this = SvfState(); }
};

// tanh with first-order antiderivative anti-aliasing (ADAA)
struct AdaaTanh
{
    double x1 = 0, f1 = 0; bool live = false;
    static double F (double x) { const double a = std::abs (x); return a + std::log1p (std::exp (-2 * a)) - 0.69314718055994531; }
    float tick (float in) { const double x = in, f = F (x); if (! live) { live = true; x1 = x; f1 = f; } const double d = x - x1, y = std::abs (d) < 1.0e-4 ? std::tanh (0.5 * (x + x1)) : (f - f1) / d; x1 = x; f1 = f; return (float) y; }
    void reset() { *this = AdaaTanh(); }
};

// Shape of the bypass, mute and mode fades: smooth at both ends
inline float fade (float x) { return x * x * (3 - 2 * x); }

// The guard at the end of each lane and the master: invalid-value cleanup, 5 Hz DC blocker, emergency ceiling.
// Leaves the sound alone up to +6 dBFS and stops it softly towards +9 dBFS. With no active effect the sound passes bit for bit.
struct Shield
{
    static constexpr float ceiling = 2.8183829f, knee = 1.9952623f; float z[2] {}, z2[2] {}, guard = 0;
    static float clip (float x) { const float a = std::abs (x); return a <= knee ? x : std::copysign (knee + (ceiling - knee) * std::tanh ((a - knee) / (ceiling - knee)), x); }
    static float ceiling4 (float x) { const float a = std::abs (x); return a <= 3.0f ? x : std::copysign (3.0f + std::tanh (a - 3.0f), x); }
    static bool clean (float* l, float* r, int n)          // true: there was an invalid value
    {
        float s = 0; for (int i = 0; i < n; ++i) s += std::abs (l[i]) + std::abs (r[i]); if (finiteBits (s)) return false;
        bool bad = false; for (auto* b : { l, r }) for (int i = 0; i < n; ++i) if (! finiteBits (b[i])) { b[i] = 0; bad = true; } return bad;
    }
    void reset() { z[0] = z[1] = z2[0] = z2[1] = guard = 0; }
    // Balances the DC of asymmetric clipping before it builds up: without clipping (and once s has decayed) the sound passes unchanged, phase included
    template <typename F> static void balanced (float* b, int n, float& s, float a, F&& top) { for (int i = 0; i < n; ++i) { s *= 1 - a; const float v = b[i] - s, y = top (v); s += a * (y - v); b[i] = y; } if (std::abs (s) < 1.0e-7f) s = 0; }
    // The ceiling after Lane Gain.  dc: the blocker that follows removes the clipping DC; otherwise it is balanced here
    float limit (float x, int c, float a, bool dc)
    {
        if (guard <= 0) return x; auto top = [this] (float v) { return v + (clip (v) - v) * guard; }; float& s = z2[c]; if (dc && s == 0) return top (x);
        s *= 1 - a; const float v = x - s, y = top (v); if (! dc) s += a * (y - v); if (std::abs (s) < 1.0e-7f) s = 0; return y;
    }
    bool process (float* l, float* r, int n, float a, bool on, bool dc, float step)      // on: an effect is running; step: how fast the ceiling withdraws while switching off
    {
        const bool bad = clean (l, r, n); if (bad) z[0] = z[1] = 0; if (on) guard = 1; else if (guard <= 0 && z[0] == 0 && z[1] == 0) return bad;
        int c = 0; const float g0 = guard; auto lim = [&] (float x, int i) { if (on) return clip (x); const float g = g0 - step * (float) i; return g <= 0 ? x : x + (clip (x) - x) * g; };
        for (auto* b : { l, r })
        {
            float s = z[c]; if (on && dc) for (int i = 0; i < n; ++i) { const float y = clip (b[i]); s += a * (y - s); b[i] = clip (y - s); }      /* ceiling first: the DC from asymmetric clipping is cleaned up as well */ else if (on) balanced (b, n, s, a, [] (float x) { return clip (x); }); else if (std::abs (s) > 1.0e-7f) for (int i = 0; i < n; ++i) { s *= 1 - a; b[i] = lim (b[i] - s, i); } else { s = 0; for (int i = 0; i < n; ++i) b[i] = lim (b[i], i); }
            z[c++] = s;
        }
        if (! on) guard = juce::jmax (0.0f, guard - step * (float) n); return bad;
    }
};

// The fuse at the very end of the chain: always runs, whatever the settings. Passes the sound bit for bit up to +15 dBFS; above that it stops softly without exceeding +18 dBFS,
// and an invalid sample (NaN / Inf) becomes silence. One integer comparison catches both cases: the bits of invalid numbers are larger than any valid magnitude
struct Fuse
{
    static constexpr float knee = 5.6234133f, top = 7.9432823f;
    static juce::uint32 bits (float x) { juce::uint32 b; std::memcpy (&b, &x, 4); return b & 0x7fffffffu; }
    static int process (float* l, float* r, int n)          // number of samples cleaned
    {
        juce::uint32 most = 0; for (int i = 0; i < n; ++i) most = juce::jmax (most, bits (l[i]), bits (r[i])); const juce::uint32 limit = bits (knee); if (most <= limit) return 0;
        int bad = 0; for (auto* b : { l, r }) for (int i = 0; i < n; ++i)
        {
            const float x = b[i]; if (! finiteBits (x)) { b[i] = 0; ++bad; } else if (bits (x) > limit) b[i] = std::copysign (juce::jmin (top, knee + (top - knee) * std::tanh ((std::abs (x) - knee) / (top - knee))), x);
        }
        return bad;
    }
};

// 3-4 band Linkwitz-Riley (LR4). The bands sum to a flat magnitude (only the phase turns);
// dry applies the same phase turn to the clean sound so that Dry/Wet does not comb-filter.
// The frequency glides logarithmically per sample over 20 ms; the filter state is never reset while dragging.
struct Crossover
{
    struct Split { SvfState a, l, h; void tick (const SvfCoef& c, float x, float& lo, float& hi) { a.tick (c, x); const float p = a.lp, q = a.hp; l.tick (c, p); h.tick (c, q); lo = l.lp; hi = h.hp; } };
    SvfCoef c[3]; Split s[2][3]; SvfState ap[2][2], dr[2][3]; juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> f[3]; bool primed = false; static constexpr float K = 1.41421356f;
    static float allpass (const SvfCoef& c, SvfState& st, float x) { st.tick (c, x); return x - 2 * c.k * st.bp; }
    void reset() { *this = Crossover(); }
    void process (int bands, const float* hz, double sr, const float* inL, const float* inR, float* const* outL, float* const* outR, float* dryL, float* dryR, int n)
    {
        for (int k = 0; k < bands - 1; ++k) { if (primed) f[k].setTargetValue (hz[k]); else { f[k].reset (sr, 0.020); f[k].setCurrentAndTargetValue (hz[k]); c[k].set (tanHz (hz[k], sr), K); } } primed = true;
        for (int i = 0; i < n; ++i)
        {
            for (int k = 0; k < bands - 1; ++k) if (f[k].isSmoothing()) c[k].set (tanHz (f[k].getNextValue(), sr), K);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float x = (ch ? inR : inL)[i]; auto* const* o = ch ? outR : outL; auto* q = s[ch]; float a, b;
                if (bands == 3) { q[0].tick (c[0], x, a, b); o[0][i] = allpass (c[1], ap[ch][0], a); q[1].tick (c[1], b, o[1][i], o[2][i]); }
                else { q[1].tick (c[1], x, a, b); a = allpass (c[2], ap[ch][0], a); b = allpass (c[0], ap[ch][1], b); q[0].tick (c[0], a, o[0][i], o[1][i]); q[2].tick (c[2], b, o[2][i], o[3][i]); }
                float& y = (ch ? dryR : dryL)[i]; for (int k = 0; k < bands - 1; ++k) y = allpass (c[k], dr[ch][k], y);
            }
        }
    }
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    float tick (float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }
    void norm (float B0, float B1, float B2, float A0, float A1, float A2)
    { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }

    void peak (float hz, float q, float gainDb, double sr)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f), w = w0 (hz, sr), al = std::sin (w) / (2 * q), c = std::cos (w);
        norm (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void shelf (bool high, float hz, float gainDb, double sr)
    {
        const float A = std::pow (10.0f, gainDb / 40.0f), w = w0 (hz, sr), c = std::cos (w) * (high ? -1.0f : 1.0f);
        const float al = std::sin (w) / 2 * std::sqrt (2.0f), sq = 2 * std::sqrt (A) * al, s = high ? -1.0f : 1.0f;
        norm (A * ((A + 1) - (A - 1) * c + sq), s * 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
              (A + 1) + (A - 1) * c + sq, s * -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
    }
    static float w0 (float hz, double sr) { return twoPi * juce::jlimit (10.0f, (float) sr * 0.47f, hz) / (float) sr; }
};

struct DelayLine
{
    std::vector<float> b; int mask = 0, w = 0;
    void prepare (int maxSamples) { const int n = juce::nextPowerOfTwo (maxSamples + 8); b.assign ((size_t) n, 0.0f); mask = n - 1; w = 0; }
    void reset() { std::fill (b.begin(), b.end(), 0.0f); }
    int  size() const { return mask + 1; }
    void push (float x) { w = (w + 1) & mask; b[(size_t) w] = x; }
    float at (int d) const { return b[(size_t) ((w - d) & mask)]; }          // d=0: last written
    float read (float d) const
    {
        d = juce::jlimit (0.0f, (float) mask - 4.0f, d);
        const int i = (int) d; const float f = d - (float) i;
        return at (i) + (at (i + 1) - at (i)) * f;
    }
    float cubic (float d) const
    {
        d = juce::jlimit (1.0f, (float) mask - 4.0f, d);
        const int i = (int) d; const float f = d - (float) i;
        const float ym = at (i - 1), y0 = at (i), y1 = at (i + 1), y2 = at (i + 2);
        const float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2 * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }
};

struct AllpassDelay
{
    DelayLine d; float g = 0.6f; int len = 100;
    float tick (float x) { const float z = d.at (len - 1), v = x - g * z; d.push (v); return z + g * v; }
};

// Band-limited read: above speed 1 the sinc kernel widens, so highs do not fold back when the pitch goes up.
// L: number of lobes on each side of the kernel (8 clean, 4 light)
template <int L> struct Sinc
{
    static constexpr int res = 256;
    static const std::vector<float>& table()
    {
        static const std::vector<float> k = []
        {
            auto bessel = [] (double x) { double s = 1, t = 1; for (int i = 1; i < 40; ++i) { t *= (x / (2.0 * i)) * (x / (2.0 * i)); s += t; } return s; };
            const double beta = L >= 8 ? 8.0 : 5.0, b0 = bessel (beta), p = juce::MathConstants<double>::pi; std::vector<float> v ((size_t) (L * res + 2), 0.0f);
            for (int i = 0; i < L * res; ++i) { const double t = (double) i / res, u = t / L, s = i == 0 ? 1.0 : std::sin (p * t) / (p * t); v[(size_t) i] = i > 0 && i % res == 0 ? 0.0f : (float) (s * bessel (beta * std::sqrt (1 - u * u)) / b0); }
            return v;
        }();
        return k;
    }
    static float scale (float rate) { return rate <= 1.0f ? 1.0f : 1.0f / (1.0f + (rate - 1.0f) * 1.08f); }
    // get (i, w): adds sample i with weight w
    template <typename F> static void read (double pos, float c, int lowest, F&& get)
    {
        const double R = L / c; const int i0 = juce::jmax (lowest, (int) std::ceil (pos - R)), i1 = (int) std::floor (pos + R); const auto* K = table().data();
        for (int i = i0; i <= i1; ++i) { const float t = (float) (std::abs ((double) i - pos) * c * res); const int k = (int) t; if (k < L * res) get (i, (K[k] + (K[k + 1] - K[k]) * (t - (float) k)) * c); }
    }
};

// 8th-order Butterworth low-pass (4 SVFs)
struct SteepLp
{
    SvfCoef c[4]; SvfState s[2][4];
    void reset() { for (auto& x : c) x.reset(); for (auto& k : s) for (auto& x : k) x.reset(); }
    void to (float hz, double sr, int n) { static const float Q[] { 0.50979558f, 0.60134489f, 0.89997622f, 2.5629154f }; for (int i = 0; i < 4; ++i) c[i].to (hz, Q[i], sr, n); }
    void next() { for (auto& x : c) x.next(); }
    float tick (int ch, float x) { for (int i = 0; i < 4; ++i) { s[ch][i].tick (c[i], x); x = s[ch][i].lp; } return x; }
};

// Hilbert pair (coefficients by Olli Niemitalo): ~90 degrees between the outputs
struct Hilbert
{
    struct Ap { float a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
                float tick (float x) { const float y = a2 * (x + y2) - x2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; } };
    Ap a[4] { { sq (0.6923878f) }, { sq (0.9360654322959f) }, { sq (0.9882295226860f) }, { sq (0.9987488452737f) } };
    Ap b[4] { { sq (0.4021921162426f) }, { sq (0.8561710882420f) }, { sq (0.9722909545651f) }, { sq (0.9952884791278f) } };
    float z = 0;
    static constexpr float sq (float v) { return v * v; }
    void tick (float x, float& i, float& q)
    {
        float u = x, v = x;
        for (auto& f : a) u = f.tick (u);
        for (auto& f : b) v = f.tick (v);
        i = z; z = u; q = v;
    }
    void reset() { *this = Hilbert(); }
};
} // namespace dsp
