#include "PitchTracker.h"

//============================================================================== pitch detector
PitchDetector::Section PitchDetector::design (bool highPass, double hz, double q, double rate)
{
    const double w = juce::MathConstants<double>::twoPi * hz / rate, c = std::cos (w), alpha = std::sin (w) / (2 * q), a0 = 1 + alpha;
    const double edge = highPass ? 1 + c : 1 - c;
    Section s;
    s.b0 = s.b2 = (float) (edge * 0.5 / a0);
    s.b1 = (float) ((highPass ? -edge : edge) / a0);
    s.a1 = (float) (-2 * c / a0);
    s.a2 = (float) ((1 - alpha) / a0);
    return s;
}

void PitchDetector::prepare (double sampleRate)
{
    step = juce::jmax (1, juce::roundToInt (sampleRate / 12000.0));
    rate = sampleRate / step;
    shortest = (int) (rate * 0.008);
    low[0] = design (false, 2500, 0.5412, sampleRate);      // 4th-order Butterworth: prevents folding before decimation
    low[1] = design (false, 2500, 1.3066, sampleRate);
    highHz = 0;
    reset();
}

void PitchDetector::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    for (auto* s : { &low[0], &low[1], &high }) s->z1 = s->z2 = 0;
    skip = at = due = 0;
    hz = clarity = 0;
}

bool PitchDetector::push (const float* l, const float* r, int n, float minHz, float maxHz)
{
    // Noise and DC below the searched range create false similarity at every lag
    if (const float f = minHz * 0.6f; ! juce::exactlyEqual (f, highHz)) { const float a = high.z1, b = high.z2; high = design (true, f, 0.7071, rate); high.z1 = a; high.z2 = b; highHz = f; }

    if (r == nullptr) r = l;      // mono
    for (int i = 0; i < n; ++i)
    {
        const float x = low[1].tick (low[0].tick (l != nullptr ? 0.5f * (l[i] + r[i]) : 0.0f));
        if (++skip < step) continue;
        skip = 0;
        const float y = high.tick (x);
        ring[(size_t) at] = ring[(size_t) (at + kSize)] = finiteBits (y) ? y : 0.0f;      // written twice: the analysis always reads one contiguous array
        at = (at + 1) & (kSize - 1);
        ++due;
    }
    if (! finiteBits (low[0].z1 + low[1].z1 + high.z1)) { reset(); return false; }
    if (due < kHop) return false;
    due = 0;
    analyse (minHz, maxHz);
    return true;
}

static float dot (const float* a, const float* b, int n) { float s = 0; for (int i = 0; i < n; ++i) s += a[i] * b[i]; return s; }

void PitchDetector::analyse (float minHz, float maxHz)
{
    hz = clarity = 0;
    const float* const end = newest();
    const int longest  = juce::jlimit (16, kMaxLag, (int) std::ceil (rate / minHz) + 2);
    const int smallest = juce::jmax (2, (int) (rate / maxHz));
    const int span = juce::jmin (kSize, longest + windowFor (longest));

    energy[0] = 0;
    for (int k = 0; k < span; ++k) energy[(size_t) k + 1] = energy[(size_t) k] + end[-1 - k] * end[-1 - k];
    if (const int w = juce::jmin (span, 256); energy[(size_t) w] < 1.0e-7f * (float) w) return;       // below -70 dBFS: silence

    // Normalised square difference: 1 = the last window is identical to the one a lag earlier
    for (int lag = 1; lag <= longest; ++lag)
    {
        const int w = juce::jmin (windowFor (lag), kSize - lag);
        const float m = energy[(size_t) w] + energy[(size_t) (w + lag)] - energy[(size_t) lag];
        nsdf[(size_t) lag] = 2 * dot (end - w, end - w - lag, w) / (m + 1.0e-12f);
    }

    // The highest peak of each positive region is a candidate; the first one close to the best is the fundamental period
    int lag = 1, count = 0; float best = 0;
    while (lag <= longest && nsdf[(size_t) lag] > 0) ++lag;
    while (lag < longest)
    {
        while (lag < longest && nsdf[(size_t) lag] <= 0) ++lag;
        int top = 0;
        for (; lag < longest && nsdf[(size_t) lag] > 0; ++lag)
        {
            const float y = nsdf[(size_t) lag];
            if (y > nsdf[(size_t) lag - 1] && y >= nsdf[(size_t) lag + 1] && (top == 0 || y > nsdf[(size_t) top])) top = lag;
        }
        if (top > 0) { peaks[(size_t) count++] = top; best = juce::jmax (best, nsdf[(size_t) top]); }
    }
    int found = 0;
    for (int i = 0; i < count && found == 0; ++i) if (nsdf[(size_t) peaks[(size_t) i]] >= 0.93f * best) found = peaks[(size_t) i];
    if (found < smallest) return;       // no candidate, or above Max

    auto vertex = [this] (int k, float& height)
    {
        const float a = nsdf[(size_t) k - 1], b = nsdf[(size_t) k], c = nsdf[(size_t) k + 1], bend = a - 2 * b + c;
        const float d = bend < -1.0e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / bend) : 0.0f;
        height = b - 0.25f * (a - c) * d;
        return (float) k + d;
    };
    float height = 0, period = vertex (found, height);
    clarity = juce::jlimit (0.0f, 1.0f, height);

    // For high notes a period is only a few samples: peaks at its multiples measure the same period more finely
    if (period < 48)
        for (int k = 2; k <= 4; ++k)
        {
            const int c = juce::roundToInt (period * (float) k);
            if (c + 2 >= longest) break;
            int top = c; for (int j = c - 1; j <= c + 1; ++j) if (nsdf[(size_t) j] > nsdf[(size_t) top]) top = j;
            float h = 0; const float p = vertex (top, h);
            if (h < 0.95f * clarity) break;
            period = p / (float) k;
        }
    hz = (float) rate / period;
}

bool PitchDetector::rooted (float f) const
{
    const float* const end = newest();
    const int w = juce::jlimit (16, kSize, juce::roundToInt (2 * rate / f));
    float total = 0, share = 0;
    for (int i = 1; i <= w; ++i) total += end[-i] * end[-i];
    for (int h = 1; h <= 2; ++h)
    {
        const float a = juce::MathConstants<float>::twoPi * f * (float) h / (float) rate, c = std::cos (a), s = std::sin (a);
        float u = 1, v = 0, re = 0, im = 0;
        for (int i = 1; i <= w; ++i) { re += end[-i] * u; im += end[-i] * v; const float t = u * c - v * s; v = u * s + v * c; u = t; }
        share += 2 * (re * re + im * im) / ((float) w * (total + 1.0e-12f));
    }
    return share > 0.04f;
}

//============================================================================== modulator
PitchTracker::PitchTracker()
{
    add (P::choice ("src", "Source", { "Input", "Sidechain" }, 0));
    add (P::pct ("conf", "Confidence", 0.85f));
    add (P::log ("smooth", "Smooth", 1, 1000, 5, "ms"));
    add (P::log ("min", "Min", 20, 500, 30, "Hz").fixed());
    add (P::log ("max", "Max", 200, 2000, 1000, "Hz").fixed());
    add (P::pct ("depth", "Depth", 1));
    det.prepare (44100);
}

void PitchTracker::reset()
{
    det.reset();
    known = false; target = note = 48; candidate = 0; votes = misses = 0;
    noteUi = note; clarityUi = 0; knownUi = false; holdUi = true;
}

// A nearby note is followed at once (vibrato, glide). A jump needs several analyses to agree on the same note:
// that filters out attack noise and the wrong octave between notes. Whenever nothing can be read the last valid note stays
void PitchTracker::decide()
{
    clarityUi.store (det.clarity, std::memory_order_relaxed);
    if (det.hz <= 0 || det.clarity < v (conf)) { votes = 0; if (++misses > 8) holdUi.store (true, std::memory_order_relaxed); return; }

    const float n = noteOf (det.hz), away = std::abs (n - target);
    if (! known || away > 0.8f)
    {
        votes = votes > 0 && std::abs (n - candidate) < 0.6f ? votes + 1 : 1;
        candidate = n;
        const float octaves = away / 12; const bool related = known && std::abs (octaves - std::round (octaves)) < 0.05f;
        if (votes < (related ? 4 : 3) || ! det.rooted (det.hz)) return;
    }
    if (! known) note = n;
    known = true; target = n; votes = misses = 0;
    knownUi.store (true, std::memory_order_relaxed); holdUi.store (false, std::memory_order_relaxed);
}

float PitchTracker::tick (const ModContext& c)
{
    const bool side = ch (src) == 1;
    const float low = v (lo), high = juce::jmax (v (hi), low * 1.5f);
    if (det.push (side ? c.sideL : c.inL, side ? c.sideR : c.inR, c.n, low, high)) decide();

    note += (target - note) * (1 - std::exp (-(float) (c.n / c.sampleRate * 1000) / v (smooth)));
    gain = v (depth);
    noteUi.store (note, std::memory_order_relaxed);

    // For targets that are not frequencies: the note's place within Min..Max
    const float a = noteOf (low), x = known ? juce::jlimit (0.0f, 1.0f, (note - a) / (noteOf (high) - a)) : 0.0f;
    phaseUi.store (x, std::memory_order_relaxed);
    return x * gain;
}

juce::String PitchTracker::noteName (float n)
{
    static const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int k = juce::jlimit (0, 127, juce::roundToInt (n));
    return juce::String (names[k % 12]) + juce::String (k / 12 - 1);
}
