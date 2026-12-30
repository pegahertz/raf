#include "LinearPhase.h"
#include "Dsp.h"

static int log2of (int n) { int k = 0; while ((1 << k) < n) ++k; return k; }
static constexpr int kSlice = 512;      // frequency points computed per step

FirBank::FirBank (double rate, int halfLen, int blockLen, int n)
    : half (halfLen), block (blockLen), size (2 * blockLen), parts (2 * halfLen / blockLen), sr (rate), fft (log2of (2 * blockLen)), fftDesign (log2of (juce::jmin (16384, 4 * halfLen))), designSize (juce::jmin (16384, 4 * halfLen))
{
    filters.resize ((size_t) n); for (auto& f : filters) for (auto& b : f.bank) b.resize ((size_t) (size * parts));
    in.resize ((size_t) size); ring.resize ((size_t) (size * parts)); for (auto* v : { &sum, &time, &alt }) v->resize ((size_t) size); grid.resize ((size_t) designSize); taps.resize ((size_t) designSize);
    // Kaiser window; centred on 'half', first coefficient 0 (odd-length symmetric FIR)
    auto bessel = [] (double x) { double s = 1, t = 1; for (int i = 1; i < 60; ++i) { t *= (x / (2.0 * i)) * (x / (2.0 * i)); s += t; } return s; };
    window.resize ((size_t) (2 * half)); const double beta = 6.0; for (int i = 0; i < 2 * half; ++i) { const double u = (double) (i - half) / half; window[(size_t) i] = i == 0 ? 0.0f : (float) (bessel (beta * std::sqrt (juce::jmax (0.0, 1 - u * u))) / bessel (beta)); }
    hz.resize ((size_t) (designSize / 2 + 1)); for (int k = 0; k <= designSize / 2; ++k) hz[(size_t) k] = (float) (k * rate / designSize);
}

//============================================================================== design
void FirBank::step (Source& src)
{
    auto& f = filters[(size_t) job]; const int target = 1 - f.cur, bins = designSize / 2 + 1, slices = (bins + kSlice - 1) / kSlice, perStep = juce::jmax (1, 2048 / size);
    if (stage == 0) { src.snapshot (job); f.zero[target] = src.isZero (job); if (f.zero[target]) { f.ready = true; job = -1; return; } }
    if (stage < slices)
    {
        const int a = stage * kSlice, n = juce::jmin (kSlice, bins - a); src.response (job, hz.data() + a, grid.data() + a, n);
        for (int k = juce::jmax (1, a); k < a + n; ++k) if (k < designSize / 2) grid[(size_t) (designSize - k)] = grid[(size_t) k];      // zero phase: the magnitude is an even function
    }
    else if (stage == slices) fftDesign.perform (grid.data(), taps.data(), true);
    else
    {
        const int p0 = (stage - slices - 1) * perStep;
        for (int p = p0; p < juce::jmin (parts, p0 + perStep); ++p)
        {
            for (int i = 0; i < block; ++i) { const int t = p * block + i; time[(size_t) i] = taps[(size_t) ((t - half) & (designSize - 1))] * window[(size_t) t]; } std::fill (time.begin() + block, time.end(), C());
            fft.perform (time.data(), f.bank[target].data() + p * size, false);
        }
        if (p0 + perStep >= parts) { f.ready = true; job = -1; return; }
    }
    ++stage;
}
void FirBank::work (Source& src, int samples)
{
    if ((credit += samples) < kChunk) return; credit -= kChunk;
    if (job < 0)
    {
        if (dirty == 0) return; int k = 0; while (((dirty >> k) & 1u) == 0) ++k; if (filters[(size_t) k].ready) return;      // the previous design has not settled yet
        dirty &= ~(1u << k); job = k; stage = 0;
    }
    step (src);
}
void FirBank::designAll (Source& src)
{
    for (int k = 0; k < (int) filters.size(); ++k) { job = k; stage = 0; while (job >= 0) step (src); } finish(); dirty = 0;
}

void FirBank::reset() { std::fill (in.begin(), in.end(), C()); std::fill (ring.begin(), ring.end(), C()); pos = slot = 0; }

//============================================================================== convolution
void FirBank::transform()
{
    slot = (slot + parts - 1) % parts; fft.perform (in.data(), ring.data() + slot * size, false); std::copy (in.begin() + block, in.end(), in.begin());
}
void FirBank::add (const Filter& f, int which, bool mirror)
{
    if (f.zero[which]) return; auto* y = reinterpret_cast<float*> (sum.data());
    for (int p = 0; p < parts; ++p)
    {
        const auto* x = reinterpret_cast<const float*> (ring.data() + ((slot + p) % parts) * size); const auto* h = reinterpret_cast<const float*> (f.bank[which].data() + p * size);
        if (! mirror) for (int k = 0; k < 2 * size; k += 2) { const float a = x[k], b = x[k + 1], c = h[k], d = h[k + 1]; y[k] += a * c - b * d; y[k + 1] += a * d + b * c; }
        else for (int k = 0; k < size; ++k) { const int m = 2 * ((size - k) & (size - 1)); const float a = x[m], b = -x[m + 1], c = h[2 * k], d = h[2 * k + 1]; y[2 * k] += a * c - b * d; y[2 * k + 1] += a * d + b * c; }
    }
}
void FirBank::inverse (C* out) { fft.perform (sum.data(), time.data(), true); std::copy (time.begin() + block, time.end(), out); }

void FirBank::render (int direct, int mirror, C* out)
{
    auto& a = filters[(size_t) direct]; auto* b = mirror >= 0 ? &filters[(size_t) mirror] : nullptr; const bool fade = a.ready || (b != nullptr && b->ready); std::fill (sum.begin(), sum.end(), C());
    add (a, a.cur, false); if (b != nullptr) add (*b, b->cur, true); inverse (out); if (! fade) return;
    std::fill (sum.begin(), sum.end(), C()); add (a, a.ready ? 1 - a.cur : a.cur, false); if (b != nullptr) add (*b, b->ready ? 1 - b->cur : b->cur, true); inverse (alt.data());
    for (int i = 0; i < block; ++i) { const float w = dsp::fade (((float) i + 1) / (float) block); out[i] += (alt[(size_t) i] - out[i]) * w; }
}
void FirBank::finish() { for (auto& f : filters) if (f.ready) { f.cur = 1 - f.cur; f.ready = false; } }

//============================================================================== LinCrossover
LinCrossover::LinCrossover (double rate, const float* f) : sampleRate (rate), fir (rate, halfFor (rate), halfFor (rate) / 4, 3)
{
    for (int k = 0; k < 3; ++k) { want[k] = f[k]; low[k].resize ((size_t) fir.block); } whole.setLength (fir.latency()); fir.designAll (*this);
}
void LinCrossover::response (int f, const float* hz, FirBank::C* out, int n) const { for (int i = 0; i < n; ++i) { const float w = hz[i] / used[f], w2 = w * w; out[i] = 1.0f / (1.0f + w2 * w2); } }

void LinCrossover::process (int bands, const float* hz, const float* l, const float* r, float* const* outL, float* const* outR, int n)
{
    for (int k = 0; k < bands - 1; ++k) if (std::abs (hz[k] - want[k]) > want[k] * 1.0e-4f) { want[k] = hz[k]; fir.request (k); } fir.work (*this, n);
    float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); whole.process (dl, dr, n);
    for (int i = 0; i < n; ++i)
    {
        int at; const bool full = fir.push (l[i], r[i], at); float pl = 0, pr = 0; const auto s = (size_t) at;
        for (int k = 0; k < bands - 1; ++k) { const auto x = low[k][s]; outL[k][i] = x.real() - pl; outR[k][i] = x.imag() - pr; pl = x.real(); pr = x.imag(); } outL[bands - 1][i] = dl[i] - pl; outR[bands - 1][i] = dr[i] - pr;
        if (full) { fir.transform(); for (int k = 0; k < bands - 1; ++k) fir.render (k, -1, low[k].data()); fir.finish(); }
    }
}
