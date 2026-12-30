#include "OutputGuard.h"
#include "Dsp.h"

static const float kCeiling = std::pow (10.0f, -0.33f / 20.0f);      // target -0.1 dBTP; the margin covers the error of the interpolator and the smooth gain

void PeakGuard::prepare (double sr, float lookMs, float releaseMs)
{
    look = juce::jmax (8, juce::roundToInt (lookMs * 0.001 * sr)); window = look + 2 * edge; mask = juce::nextPowerOfTwo (window + 2) - 1; qv.assign ((size_t) mask + 1, 1.0f); qt.assign ((size_t) mask + 1, 0); box.assign ((size_t) look, 1.0f); boxSum = look; for (auto& h : hist) h.assign ((size_t) (2 * taps), 0.0f);
    latency = taps / 2 + look - 1 + edge; dly.setLength (latency); relFast = dsp::timeCoef (releaseMs, sr); attSlow = dsp::timeCoef (3 * releaseMs, sr); relSlow = dsp::timeCoef (8 * releaseMs, sr);
    // Kaiser-windowed sinc: the points at 1/8 .. 7/8 between x[i] and x[i + 1]
    auto bessel = [] (double x) { double s = 1, q = 1; for (int i = 1; i < 40; ++i) { q *= (x / (2.0 * i)) * (x / (2.0 * i)); s += q; } return s; }; const double pi = juce::MathConstants<double>::pi, beta = 3.6;      // narrow transition band: peaks close to Nyquist are seen too
    for (int p = 0; p < phases; ++p) for (int k = 0; k < taps; ++k) { const double d = k - (taps / 2 - 1) - (p + 1) * 0.125, u = d / (taps / 2); phase[p][k] = (float) (std::sin (pi * d) / (pi * d) * bessel (beta * std::sqrt (juce::jmax (0.0, 1 - u * u))) / bessel (beta)); }
}

float PeakGuard::process (float* l, float* r, int n)
{
    float low = 1, g[kMaxBlock]; const float refine = 0.75f * kCeiling;
    for (int i = 0; i < n; ++i)
    {
        // hist is written twice: the last 'taps' samples can always be read contiguously
        float p = 0; w = w + 1 < taps ? w + 1 : 0; for (int c = 0; c < 2; ++c) { auto* h = hist[c].data(); h[w] = h[w + taps] = (c ? r : l)[i]; }
        quiet = juce::jmax (std::abs (l[i]), std::abs (r[i])) > 0.3f ? taps : juce::jmax (0, quiet - 1);      // no interpolation needed unless there is a loud sample in the window
        if (quiet > 0) for (auto& hv : hist)
        {
            const float* x = hv.data() + w + 1; auto at = [&] (int k) { float a = 0; for (int j = 0; j < taps; ++j) a += x[j] * phase[k][j]; return std::abs (a); };
            float m = juce::jmax (std::abs (x[taps / 2 - 1]), at (1), at (3), at (5)); if (m > refine) m = juce::jmax (juce::jmax (m, at (0)), at (2), at (4), at (6)); p = juce::jmax (p, m);
        }
        // Running minimum of the needed gain (monotonic queue), then release, then a box average: it goes down before the peak and stays there throughout
        const float need = p > kCeiling ? kCeiling / p : 1.0f; while (head != tail && qv[(size_t) ((tail - 1) & mask)] >= need) tail = (tail - 1) & mask; qv[(size_t) tail] = need; qt[(size_t) tail] = t; tail = (tail + 1) & mask; while (qt[(size_t) head] <= t - window) head = (head + 1) & mask; ++t;
        const float m = qv[(size_t) head]; fast = juce::jmin (m, fast + (1 - fast) * relFast); slow += (m - slow) * (m < slow ? attSlow : relSlow); const float s = juce::jmin (fast, juce::jmax (m, slow));
        boxSum += s - box[(size_t) boxPos]; box[(size_t) boxPos] = s; if (++boxPos >= look) { boxPos = 0; double e = 0; for (float x : box) e += x; boxSum = e; } g[i] = juce::jmin (1.0f, (float) (boxSum / look)); low = juce::jmin (low, g[i]);
    }
    dly.process (l, r, n); for (int i = 0; i < n; ++i) { l[i] = juce::jlimit (-kCeiling, kCeiling, l[i] * g[i]); r[i] = juce::jlimit (-kCeiling, kCeiling, r[i] * g[i]); } return low;
}

OutputGuard::OutputGuard (int m, double sr) : mode (m), sampleRate (sr)
{
    if (mode == tpLimit) { peak.prepare (sr, 1.5f, 60); latency = peak.latency; late.setLength (peak.latency); return; }
    over = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true); over->initProcessing ((size_t) kMaxBlock); peak.prepare (sr, 0.5f, 25); latency = juce::roundToInt (over->getLatencyInSamples()) + peak.latency;
    mirror = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true); mirror->initProcessing ((size_t) kMaxBlock); late.setLength (peak.latency);
}

void OutputGuard::clearReference() { if (mirror != nullptr) mirror->reset(); late.reset(); }
void OutputGuard::reference (float* l, float* r, int n)
{
    if (mirror != nullptr) { float* ch[2] { l, r }; juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n); mirror->processSamplesUp (blk); mirror->processSamplesDown (blk); }
    late.process (l, r, n);
}

void OutputGuard::process (float* l, float* r, int n)
{
    float cut = 0; if (over != nullptr)
    {
        float* ch[2] { l, r }; juce::dsp::AudioBlock<float> blk (ch, 2, (size_t) n); auto up = over->processSamplesUp (blk); float top = 0; constexpr float knee = 0.6f, room = 0.96f - knee; auto curve = [] (float a) { return knee + room * std::tanh ((a - knee) / room); };
        for (size_t c = 0; c < 2; ++c) { auto* x = up.getChannelPointer (c); for (int i = 0; i < 4 * n; ++i) { const float a = std::abs (x[i]); if (a <= knee) continue; top = juce::jmax (top, a); x[i] = std::copysign (curve (a), x[i]); } }
        over->processSamplesDown (blk); if (top > knee) cut = dsp::toDb (top) - dsp::toDb (curve (top));
    }
    cut -= dsp::toDb (peak.process (l, r, n)); cutNow = cut; reduction.store (juce::jmax (reduction.load (std::memory_order_relaxed) * 0.9f, cut), std::memory_order_relaxed);
}
