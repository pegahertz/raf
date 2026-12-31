#include "Fx27.h"
#include "LiveTap.h"
#if defined (__SSE2__) || defined (_M_X64)
 #define RAF_SSE2 1
 #include <emmintrin.h>
#else
 #define RAF_SSE2 0
#endif

using namespace dsp;

namespace
{
//============================================================================== LIMITER
// Look-ahead limiter with a constant cost per sample: a monotonic queue finds the lowest gain needed in the window, a box average turns it into a smooth ramp that ends on time.
// True Peak: the wave between the samples is computed at 4x (48-tap Kaiser sinc) and the top of each arch is read from a parabola, which is finer than 8x.
// The latency is the same with and without True Peak and stays below 2 ms, so Live mode plays the same limiter
struct PeakLine : LatentConfig
{
    static constexpr int taps = 48, edge = 16; static constexpr float margin = 0.95f;      // edge: samples protected on both sides of a peak; margin: 0.45 dB for the moving gain, which bends the wave between the samples
    float phase[3][taps] {}, hist[2][taps + kChunk] {}, last[2] {}; std::vector<float> box, qv; std::vector<juce::int64> qt; DelayComp dly; double sr, sum = 0; float fast = 1, slow = 1;
    int look, window, mask, at = 0, head = 0, tail = 0; juce::int64 t = 0;

    static int lookFor (double rate) { return juce::jmax (8, juce::roundToInt (0.001 * rate)); }
    static int latencyFor (double rate) { return taps / 2 + lookFor (rate) - 1 + edge; }

    explicit PeakLine (double rate) : sr (rate)
    {
        look = lookFor (sr); window = look + 2 * edge; mask = juce::nextPowerOfTwo (window + 2) - 1; latency = latencyFor (sr); dly.setLength (latency);
        auto bessel = [] (double x) { double s = 1, q = 1; for (int i = 1; i < 40; ++i) { q *= (x / (2.0 * i)) * (x / (2.0 * i)); s += q; } return s; }; const double p = juce::MathConstants<double>::pi, beta = 3.6;
        for (int k = 0; k < 3; ++k) for (int j = 0; j < taps; ++j) { const double d = j - (taps / 2 - 1) - (k + 1) * 0.25, u = d / (taps / 2); phase[k][j] = (float) (std::sin (p * d) / (p * d) * bessel (beta * std::sqrt (juce::jmax (0.0, 1 - u * u))) / bessel (beta)); }
        box.resize ((size_t) look); qv.resize ((size_t) mask + 1); qt.resize ((size_t) mask + 1); clear();
    }
    void clear()
    {
        juce::zeromem (hist, sizeof (hist)); last[0] = last[1] = 0; std::fill (box.begin(), box.end(), 1.0f); std::fill (qv.begin(), qv.end(), 1.0f); std::fill (qt.begin(), qt.end(), (juce::int64) 0); dly.reset(); sum = look; fast = slow = 1; at = head = tail = 0; t = 0;
    }

    // Highest level around each of the n samples that sit in the middle of the filter
    void levels (const float* l, const float* r, int n, float c, bool truePeak, float* p)
    {
        std::fill_n (p, n, 0.0f);
        for (int k = 0; k < 2; ++k)
        {
            float* h = hist[k]; std::copy_n (k ? r : l, n, h + taps); const float* x = h + 1; const float* mid = x + taps / 2 - 1;      // x[i .. i + taps - 1] belongs to output i
            for (int i = 0; i < n; ++i) p[i] = juce::jmax (p[i], std::abs (mid[i]));
            float top = 0; if (truePeak) for (int i = 0; i < n + taps - 1; ++i) top = juce::jmax (top, std::abs (x[i])); if (top > 0.4f * c) between (k, x, mid, n, p); else last[k] = 0;      // too quiet: nothing between the samples can reach the ceiling
            std::copy (h + n, h + n + taps, h);
        }
    }
    // Four samples at a time. The line of points is: sample, three between, next sample ...; a point no lower than its neighbours is the top of an arch
    void between (int k, const float* x, const float* mid, int n, float* p)
    {
        const int m = (n + 3) & ~3; float v[4][kChunk + 8] {}; for (int i = 0; i <= n; ++i) v[0][i + 1] = mid[i];
       #if RAF_SSE2
        for (int i = 0; i < m; i += 4)
        {
            __m128 a = _mm_setzero_ps(), b = a, c = a; for (int j = 0; j < taps; ++j) { const __m128 s = _mm_loadu_ps (x + i + j); a = _mm_add_ps (a, _mm_mul_ps (s, _mm_set1_ps (phase[0][j]))); b = _mm_add_ps (b, _mm_mul_ps (s, _mm_set1_ps (phase[1][j]))); c = _mm_add_ps (c, _mm_mul_ps (s, _mm_set1_ps (phase[2][j]))); }
            _mm_storeu_ps (v[1] + i + 1, a); _mm_storeu_ps (v[2] + i + 1, b); _mm_storeu_ps (v[3] + i + 1, c);
        }
        v[3][0] = last[k]; last[k] = v[3][n]; float top[kChunk + 8];
        const __m128 sign = _mm_set1_ps (-0.0f), half = _mm_set1_ps (0.5f), least = _mm_set1_ps (1.0e-6f);
        auto arch = [&] (__m128 before, __m128 now, __m128 after)      // height of the parabola through three points
        {
            const __m128 s = _mm_and_ps (now, sign), a = _mm_xor_ps (now, s), b = _mm_xor_ps (before, s), c = _mm_xor_ps (after, s), bow = _mm_sub_ps (a, _mm_mul_ps (half, _mm_add_ps (b, c))), tilt = _mm_mul_ps (half, _mm_sub_ps (c, b));
            const __m128 is = _mm_and_ps (_mm_and_ps (_mm_cmpge_ps (a, b), _mm_cmpge_ps (a, c)), _mm_cmpgt_ps (bow, least)), more = _mm_div_ps (_mm_mul_ps (tilt, tilt), _mm_mul_ps (_mm_set1_ps (4), _mm_max_ps (bow, least))); return _mm_add_ps (a, _mm_and_ps (is, more));
        };
        for (int i = 1; i <= m; i += 4)
        {
            const __m128 a = _mm_loadu_ps (v[0] + i), b = _mm_loadu_ps (v[1] + i), c = _mm_loadu_ps (v[2] + i), d = _mm_loadu_ps (v[3] + i), d0 = _mm_loadu_ps (v[3] + i - 1), a1 = _mm_loadu_ps (v[0] + i + 1);
            _mm_storeu_ps (top + i - 1, _mm_max_ps (_mm_max_ps (arch (d0, a, b), arch (a, b, c)), _mm_max_ps (arch (b, c, d), arch (c, d, a1))));
        }
       #else      // the same one sample at a time, for processors without SSE2
        for (int i = 0; i < m; ++i) for (int q = 0; q < 3; ++q) { float a = 0; for (int j = 0; j < taps; ++j) a += x[i + j] * phase[q][j]; v[q + 1][i + 1] = a; }
        v[3][0] = last[k]; last[k] = v[3][n]; float top[kChunk + 8];
        auto arch = [] (float before, float now, float after)
        {
            const float s = now < 0 ? -1.0f : 1.0f, a = now * s, b = before * s, c = after * s, bow = a - 0.5f * (b + c), tilt = 0.5f * (c - b); return a >= b && a >= c && bow > 1.0e-6f ? a + tilt * tilt / (4 * bow) : a;
        };
        for (int i = 1; i <= m; ++i) top[i - 1] = juce::jmax (arch (v[3][i - 1], v[0][i], v[1][i]), arch (v[0][i], v[1][i], v[2][i]), arch (v[1][i], v[2][i], v[3][i]), arch (v[2][i], v[3][i], v[0][i + 1]));
       #endif
        for (int i = 0; i < n; ++i) p[i] = juce::jmax (p[i], top[i]);
    }

    float process (float* l, float* r, int n, float c, float releaseMs, bool truePeak)      // returns the lowest gain
    {
        float p[kChunk], g[kChunk], low = 1; levels (l, r, n, c, truePeak, p); const float goal = truePeak ? c * margin : c, back = timeCoef (releaseMs, sr), press = timeCoef (3 * releaseMs, sr), ease = timeCoef (8 * releaseMs, sr);
        for (int i = 0; i < n; ++i)
        {
            const float need = p[i] > goal ? goal / p[i] : 1.0f; while (head != tail && qv[(size_t) ((tail - 1) & mask)] >= need) tail = (tail - 1) & mask; qv[(size_t) tail] = need; qt[(size_t) tail] = t; tail = (tail + 1) & mask; while (qt[(size_t) head] <= t - window) head = (head + 1) & mask; ++t;
            // Two releases: a lone peak lets go at the Release time, long reduction builds up a second, slower one, so dense music does not pump
            const float m = qv[(size_t) head]; fast = juce::jmin (m, fast + (1 - fast) * back); slow += (m - slow) * (m < slow ? press : ease); const float s = juce::jmin (fast, slow);
            sum += s - box[(size_t) at]; box[(size_t) at] = s; if (++at >= look) { at = 0; double e = 0; for (float x : box) e += x; sum = e; } g[i] = juce::jmin (1.0f, (float) (sum / look)); low = juce::jmin (low, g[i]);
        }
        dly.process (l, r, n); for (int i = 0; i < n; ++i) { l[i] = juce::jlimit (-c, c, l[i] * g[i]); r[i] = juce::jlimit (-c, c, r[i] * g[i]); } return low;
    }
};

struct Limiter : Fx
{
    enum { gain, ceil, release, truePeak }; LiveTap& tap; PeakLine* line = nullptr; Ramp in; OnePole dc[2], rdc[2]; DelayComp late;
    explicit Limiter (LiveTap& t) : tap (t)
    {
        add (P::lin ("gain", "Gain", 0, 36, 0, "dB")); add (P::lin ("ceil", "Ceiling", -24, 0, -0.3f, "dB")); add (P::log ("rel", "Release", 1, 1000, 60, "ms")); add (P::toggle ("tp", "True Peak", true).cond ("v27", 1));
    }
    int config() const override { return 1; }
    ModuleConfig::Ptr makeConfig (double rate) override { return new PeakLine (rate); }
    void adopt (ModuleConfig* c) override { auto* x = static_cast<PeakLine*> (c); if (x == line) return; line = x; clear(); }
    int  warmUp() const override { return line != nullptr ? line->latency : 0; }
    void init() override { line = nullptr; late.setLength (PeakLine::latencyFor (sr)); }
    void clear() override { if (line != nullptr) line->clear(); in.reset(); dc[0].reset(); dc[1].reset(); }

    // Delta: the DC filter at the input is applied to the clean sound as well; only the reduction remains
    float dcHz() const override { return 5; } bool dcFree() const override { return true; }
    void clearReference() override { late.reset(); rdc[0] = dc[0]; rdc[1] = dc[1]; }
    void reference (const float* l, const float* r, float* a, float* b, int n, const ChunkInfo&) override { rdc[0].setHz (5, sr); rdc[1].setHz (5, sr); for (int i = 0; i < n; ++i) { a[i] = rdc[0].hp (l[i]); b[i] = rdc[1].hp (r[i]); } late.process (a, b, n); }

    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        if (line == nullptr) return; in.to (db (v (gain)), n); dc[0].setHz (5, sr); dc[1].setHz (5, sr); for (int i = 0; i < n; ++i) { const float k = in.next(); l[i] = dc[0].hp (l[i]) * k; r[i] = dc[1].hp (r[i]) * k; }
        const bool watched = tap.wanted(); const float before = watched ? LiveTap::peak (l, r, n) : 0.0f, low = line->process (l, r, n, db (v (ceil)), v (release), on (truePeak)); if (watched) tap.add (before, LiveTap::peak (l, r, n), -toDb (low), n, sr);
    }
};

//============================================================================== TRANSIENT SHAPER
// Two detectors that do not know each other. Attack listens to how far a fast follower is ahead of a slower one behind it: that is zero as soon as the slower one has arrived.
// Sustain listens to how far the sound has fallen below its own held peak: that is zero while the sound rises. So neither knob reaches into the part of the other
struct Transient : Fx
{
    float peak = 0, chase = 0, held = 0, ga = 0, gs = 0; Ramp ro, ra, rs;
    Transient() { add (P::bip ("att", "Attack", 0.3f)); add (P::bip ("sus", "Sustain", 0)); add (P::log ("speed", "Speed", 2, 80, 15, "ms")); add (P::lin ("out", "Output", -24, 12, 0, "dB")); }
    void clear() override { peak = chase = held = ga = gs = 0; ro.reset(); ra.reset(); rs.reset(); }
    void process (float* l, float* r, int n, const ChunkInfo&) override
    {
        const float speed = v (2), up = timeCoef (0.3f, sr), down = timeCoef (speed * 2, sr), follow = timeCoef (speed, sr), fall = timeCoef (speed * 12, sr), sm = timeCoef (0.7f, sr), slow = timeCoef (4, sr), quick = timeCoef (0.06f, sr);
        ra.to (v (0) * 18, n); rs.to (v (1) * 18, n); ro.to (v (3), n);
        for (int i = 0; i < n; ++i)
        {
            const float x = juce::jmax (std::abs (l[i]), std::abs (r[i])) + 1.0e-5f; peak += (x - peak) * (x > peak ? up : down);
            if (chase < peak) chase += (peak - chase) * follow; else chase = peak;
            if (held > peak) held += (peak - held) * fall; else held = peak;
            const float a = juce::jlimit (0.0f, 1.0f, toDb (peak / juce::jmax (1.0e-6f, chase)) / 12.0f), s = juce::jlimit (0.0f, 1.0f, toDb (held / juce::jmax (1.0e-6f, peak, x)) / 12.0f) * (1 - juce::jmin (1.0f, a * 4));
            ga += (a - ga) * sm; gs += (s - gs) * (s < gs ? quick : slow);      // when the next hit comes the lifted tail lets go at once
            const float g = std::pow (10.0f, (ga * ra.next() + gs * rs.next() + ro.next()) * 0.05f); l[i] *= g; r[i] *= g;
        }
    }
};
} // namespace

Module* makeLimiter()   { auto* past = makeLimiter26(); return new TwoEngines (past, new Limiter (*past->live()), true); }
Module* makeTransient() { return new TwoEngines (makeTransient26(), new Transient()); }
