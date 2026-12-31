#include "ScaleLock.h"
#include "Dsp.h"

using namespace dsp;

namespace
{
struct Scale { const char* name; std::initializer_list<int> steps; };
const Scale scales[] { { "Off", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } }, { "Major", { 0, 2, 4, 5, 7, 9, 11 } }, { "Minor", { 0, 2, 3, 5, 7, 8, 10 } }, { "Dorian", { 0, 2, 3, 5, 7, 9, 10 } }, { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 } },
                       { "Pent Maj", { 0, 2, 4, 7, 9 } }, { "Pent Min", { 0, 3, 5, 7, 10 } }, { "Maj Chord", { 0, 4, 7 } }, { "Min Chord", { 0, 3, 7 } }, { "Maj7", { 0, 4, 7, 11 } }, { "Min7", { 0, 3, 7, 10 } }, { "Sus4", { 0, 5, 7 } }, { "Fifths", { 0, 7 } }, { "Octaves", { 0 } } };
constexpr int numScales = (int) std::size (scales);

float wrapPhase (float p) { return p - twoPi * std::round (p / twoPi); }
// Largest error 0.0003 radians: two tenths of a thousandth of a bin in the frequency estimate
float quickAtan2 (float y, float x)
{
    const float ax = std::abs (x), ay = std::abs (y), hi = juce::jmax (ax, ay); if (hi < 1.0e-30f) return 0; const float a = juce::jmin (ax, ay) / hi, s = a * a; float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax) r = 0.5f * pi - r; if (x < 0) r = pi - r; return y < 0 ? -r : r;
}
// Main lobe of the Hann window, energy 1: how a sine at a fractional place spreads over the bins
struct Lobe
{
    static constexpr int per = 64, half = 4; float t[per * half + 2];
    Lobe() { for (int i = 0; i < per * half + 2; ++i) { const double d = (double) i / per, s = i == 0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d); t[i] = (float) ((i == per ? 0.5 : s / (1 - d * d)) / std::sqrt (1.5)); } }
    float at (float d) const { const float x = std::abs (d) * per; const int i = (int) x; return i >= per * half ? 0.0f : t[i] + (t[i + 1] - t[i]) * (x - (float) i); }
};
const Lobe& lobe() { static const Lobe l; return l; }
}

juce::StringArray ScaleLock::scaleNames() { juce::StringArray s; for (auto& x : scales) s.add (x.name); return s; }
juce::StringArray ScaleLock::rootNames() { return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; }
int ScaleLock::steps (int s) { static const auto masks = [] { std::array<int, numScales> m {}; for (int i = 0; i < numScales; ++i) for (int k : scales[i].steps) m[(size_t) i] |= 1 << k; return m; }(); return masks[(size_t) juce::jlimit (0, numScales - 1, s)]; }

void ScaleLock::prepare (double rate)
{
    sr = rate; lobe(); steps (0); split = (float) (2500.0 * N / sr);
    for (int i = 0; i < notes; ++i) { const double f = 440.0 * std::pow (2.0, (i - 69) / 12.0); bin[i] = (float) (f * N / sr); speed[i] = 1 - std::exp (-(float) (hop / sr) / juce::jlimit (0.004f, 0.3f, (float) (14.0 / f))); } clear();
}
void ScaleLock::clear()
{
    juce::zeromem (amp, sizeof (amp)); juce::zeromem (phase, sizeof (phase)); juce::zeromem (rot, sizeof (rot)); juce::zeromem (around, sizeof (around)); for (auto* a : { last, out }) for (int c = 0; c < 2; ++c) std::fill (a[c], a[c] + B, C());
}
void ScaleLock::tables (int scale, int root)
{
    if (scale == curScale && root == curRoot) return; curScale = scale; curRoot = root; int k = -100; for (int i = 0; i <= notes; ++i) { if (allows (scale, root, i)) k = i; before[i] = k; } k = 1000; for (int i = notes; i >= 0; --i) { if (allows (scale, root, i)) k = i; after[i] = k; }
}
int ScaleLock::nearest (float m) const { const int i = juce::jlimit (0, notes - 1, (int) std::floor (m)), a = before[i], b = after[i + 1]; const int n = m - (float) a <= (float) b - m ? a : b; return juce::jlimit (0, notes - 1, n); }

void ScaleLock::process (C* yl, C* yr, int scale, int root, float amount)
{
    tables (scale, root); C* const y[2] { yl, yr }; constexpr float perBin = (float) N / (twoPi * hop), turn = twoPi * hop / N; const float toHz = (float) sr / N / 440.0f; for (auto& o : out) std::fill (o, o + B, C());

    // The true frequency of each bin: phase advance since the previous frame, both channels together
    for (int k = 0; k < B; ++k)
    {
        const C c = yl[k] * std::conj (last[0][k]) + yr[k] * std::conj (last[1][k]); last[0][k] = yl[k]; last[1][k] = yr[k]; pow[k] = std::norm (yl[k]) + std::norm (yr[k]);
        C q = c; switch (k & 3) { case 1: q = { c.imag(), -c.real() }; break; case 2: q = -c; break; case 3: q = { -c.imag(), c.real() }; break; default: break; }      // own advance of the bin centre: k x 90 degrees
        hz[k] = juce::jmax (0.3f, (float) k + quickAtan2 (q.imag(), q.real()) * perBin); pitch[k] = 69 + 12 * std::log2 (hz[k] * toHz);
    }

    // Below the split: energy is gathered onto notes
    float sum[2][notes] {}, best[notes] {}; int at[notes] {}; const int top = juce::jmin (B - 1, (int) split + 3);
    for (int k = 1; k < top; ++k) if (hz[k] < split && pow[k] > 1.0e-14f) { const int j = nearest (pitch[k]); const float d = pitch[k] - (float) j, g = std::exp2 (-2 * d * d); sum[0][j] += std::norm (yl[k]) * g; sum[1][j] += std::norm (yr[k]) * g; if (pow[k] * g > best[j]) { best[j] = pow[k] * g; at[j] = k; } }
    const auto& shape = lobe();
    for (int j = 0; j < notes && bin[j] < split; ++j)
    {
        // A hit is recognised from the total energy around the note, not from the note's share: in noise that share swings between 0 and everything from frame to frame
        const int mid = juce::roundToInt (bin[j]); float close = 0; for (int k = juce::jmax (1, mid - 2); k <= juce::jmin (B - 1, mid + 2); ++k) close += pow[k]; const bool strike = close > 8 * around[j]; around[j] += (close - around[j]) * (strike ? 1.0f : 0.33f);
        const float had = power (j), now = sum[0][j] + sum[1][j]; if (had < 1.0e-13f && now < 1.0e-13f) { amp[0][j] = amp[1][j] = 0; continue; } const float rate = had > 4 * around[j] ? juce::jmax (speed[j], 0.35f) : speed[j];      // when the sound stops the note does not ring on
        const bool same = best[j] > 0 && std::abs (pitch[at[j]] - (float) j) < 0.03f;      // already in tune: the phase settles slowly onto the sound's own and the sound passes as it is
        for (int c = 0; c < 2; ++c)
        {
            float &a = amp[c][j], &p = phase[c][j]; const float heard = best[j] > 0 ? std::arg (y[c][at[j]]) + pi * (float) (at[j] & 1) : 0.0f;
            if ((strike || had < 1.0e-13f) && best[j] > 0) { a = std::sqrt (sum[c][j]); p = heard; } else { a = std::sqrt (a * a + (sum[c][j] - a * a) * rate); p = wrapPhase (p + turn * bin[j]); if (same) p += wrapPhase (heard - p) * 0.15f; }
            if (a < 1.0e-7f) continue; const C z = std::polar (a, p);
            for (int k = juce::jmax (1, mid - 3); k <= juce::jmin (B - 1, mid + 3); ++k) { const float s = (k & 1) != 0 ? -1.0f : 1.0f; out[c][k] += z * (s * shape.at ((float) k - bin[j])); if (bin[j] < 4) out[c][k] += std::conj (z) * (s * shape.at ((float) k + bin[j])); }      // the lowest notes also carry leakage from the negative frequency
        }
    }

    // Above the split: peaks move to the nearest allowed note together with their surroundings
    auto isPeak = [&] (int k) { const float p = pow[k]; return p > 1.0e-14f && p > pow[k - 1] && p >= pow[k + 1] && (k < 2 || p > pow[k - 2]) && (k > B - 3 || p >= pow[k + 2]); };
    const int start = juce::jlimit (1, B - 2, (int) split - 3); std::copy (rot, rot + B, rotNext); int from = start, pk = -1; for (int k = start; k < B - 1 && pk < 0; ++k) if (isPeak (k)) pk = k;
    while (pk >= 0)
    {
        int nx = -1; for (int k = pk + 1; k < B - 1; ++k) if (isPeak (k)) { nx = k; break; } int to = B - 2; if (nx > 0) { to = pk; for (int k = pk; k <= nx; ++k) if (pow[k] < pow[to]) to = k; }
        if (hz[pk] >= split)
        {
            const int j = nearest (pitch[pk]); const float d = pitch[pk] - (float) j, df = bin[j] - hz[pk]; const int di = juce::roundToInt (df); float th = wrapPhase (rot[pk] + turn * df); if (std::abs (d) < 0.03f) th *= 0.85f; const C z = std::polar (std::exp2 (-d * d), th + pi * (df - (float) di));
            for (int k = from; k <= to; ++k) { rotNext[k] = th; if (const int t = k + di; hz[k] >= split && t > 0 && t < B - 1) { const float x = std::abs ((float) t - bin[j]) - 2; const C q = x > 0 ? z * std::exp2 (-2 * x * x) : z; out[0][t] += yl[k] * q; out[1][t] += yr[k] * q; } }      // the lobe of a sine is +-2 bins; anything further away does not belong to the note
        }
        from = to + 1; pk = nx;
    }
    std::copy (rotNext, rotNext + B, rot); for (int c = 0; c < 2; ++c) for (int k = 0; k < B; ++k) y[c][k] += (out[c][k] - y[c][k]) * amount;
}
