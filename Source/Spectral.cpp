#include "Spectral.h"

#ifdef _MSC_VER
 #define RAF_NOINLINE __declspec(noinline)
#else
 #define RAF_NOINLINE __attribute__((noinline))
#endif

using namespace dsp;

    Spectral::Spectral()
    {
        add (P::toggle ("frz", "Freeze", false)); add (P::pct ("blur", "Blur", 0)); add (P::lin ("shift", "Shift", -24, 24, 0, "st")); add (P::bip ("prism", "Prism", 0)); add (P::lin ("form", "Formant", -12, 12, 0, "st"));
        add (P::lin ("tilt", "Tilt", -6, 6, 0, "dB/o")); add (P::lin ("gate", "Gate", -90, 0, -90, "dB")); add (P::pct ("mix", "Mix", 1));
        add (P::choice ("scale", "Scale", ScaleLock::scaleNames(), 0)); add (P::choice ("root", "Root", ScaleLock::rootNames(), 0).condAny ("scale", { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 })); add (P::pct ("lock", "Lock", 1).condAny ("scale", { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 }));
        win.resize (N); for (int i = 0; i < N; ++i) win[(size_t) i] = hann ((float) i / N);
        for (int c = 0; c < 2; ++c) { in[c].resize (N); ola[c].resize (N); X[c].resize (B); Y[c].resize (B); for (auto* x : { &M[c], &phi[c], &last[c], &om[c] }) x->resize (B); } for (auto* x : { &gs, &rot, &rotN, &power, &envl, &logF }) x->resize (B + 1); buf.resize (N); spec.resize (N);
    }
    void Spectral::init() { keeper.prepare (sr); dry.setLength (N - 1); for (int k = 0; k < B; ++k) logF[(size_t) k] = std::log2 (juce::jmax (0.5f, (float) k) * (float) sr / N / 1000.0f); }
    void Spectral::clear() { keeper.clear(); locking = false; auto z = [] (std::vector<float>& x) { std::fill (x.begin(), x.end(), 0.0f); }; for (int c = 0; c < 2; ++c) for (auto* x : { &in[c], &ola[c], &M[c], &phi[c], &last[c], &om[c] }) z (*x); z (rot); std::fill (gs.begin(), gs.end(), 1.0f); dry.reset(); pos = count = 0; shifting = false; }

    static float wrap (float p) { return p - twoPi * std::round (p / twoPi); }


    // UI and scale lock: functions apart from the frame calculation, so the old maths stay as they were while the lock is off
    RAF_NOINLINE void Spectral::publishIn() { for (size_t k = 0; k < (size_t) B; ++k) tapIn[k].store (juce::jmax (std::norm (X[0][k]), std::norm (X[1][k])), std::memory_order_relaxed); }
    RAF_NOINLINE void Spectral::publishOut()
    {
        for (size_t k = 0; k < (size_t) B; ++k) tapOut[k].store (juce::jmax (std::norm (Y[0][k]), std::norm (Y[1][k])), std::memory_order_relaxed); if (locking) for (int i = 0; i < ScaleLock::notes; ++i) note[i].store (keeper.power (i), std::memory_order_relaxed);
        lockUi.store (locking ? v (lock) : 0.0f, std::memory_order_relaxed); gateUi.store (v (gate), std::memory_order_relaxed); seq.fetch_add (1, std::memory_order_release);
    }
    RAF_NOINLINE void Spectral::keepToScale()
    {
        const int s = ch (scale); const float amount = v (lock); if (s <= 0 || amount < 0.001f) { locking = false; return; } if (! locking) { locking = true; keeper.clear(); } keeper.process (Y[0].data(), Y[1].data(), s, ch (root), amount);
    }

    void Spectral::frame()
    {
        for (int i = 0; i < N; ++i) { const size_t k = (size_t) ((pos + i) & (N - 1)); buf[(size_t) i] = { in[0][k] * win[(size_t) i], in[1][k] * win[(size_t) i] }; } fft.perform (buf.data(), spec.data(), false);
        for (int k = 0; k < B; ++k) { const C a = spec[(size_t) k], b = std::conj (spec[(size_t) ((N - k) & (N - 1))]); X[0][(size_t) k] = (a + b) * 0.5f; const C e = (a - b) * 0.5f; X[1][(size_t) k] = { e.imag(), -e.real() }; } if (showing) publishIn();

        // 1) Gate: components below the threshold are reduced
        const float gt = v (gate), thr = std::pow (10.0f, gt * 0.05f) * (float) N * 0.25f; const bool gating = gt > -89.5f;
        for (size_t k = 0; k < (size_t) B; ++k) { float g = 1; if (gating) { const float m = juce::jmax (std::norm (X[0][k]), std::norm (X[1][k])) / (thr * thr); g = juce::jmin (1.0f, m * m); } gs[k] += (g - gs[k]) * 0.6f; if (gs[k] < 0.9999f) { X[0][k] *= gs[k]; X[1][k] *= gs[k]; } }

        // 2) Freeze / Blur: magnitude and instantaneous frequency are held, the phase keeps advancing
        const float bl = v (blur), a = 1 - std::exp (-(float) (hop / sr) / (0.01f + bl * bl * 3.0f)), up = std::sqrt (a), bw = juce::jmin (1.0f, bl * 12); const bool frz = on (freeze);
        for (size_t c = 0; c < 2; ++c) for (size_t k = 0; k < (size_t) B; ++k)
        {
            const C x = X[c][k]; const float m = std::abs (x), p = std::arg (x), exp0 = twoPi * (float) (((int) k * hop) & (N - 1)) / N, w = exp0 + wrap (p - last[c][k] - exp0); last[c][k] = p; auto &mm = M[c][k], &ph = phi[c][k], &o = om[c][k];
            if (frz) { ph = wrap (ph + o); Y[c][k] = std::polar (mm, ph); }
            else if (bw > 0) { ph = wrap (ph + o); if (m > 0.5f * mm) o = w; mm += (m - mm) * (m > mm ? up : a); Y[c][k] = x + (std::polar (mm, ph) - x) * bw; }
            else { mm = m; ph = p; o = w; Y[c][k] = x; }
        }

        // 3) Shift / Prism: each peak moves to its new frequency with its surroundings (phase locked)
        const float st = v (shift), pr = v (prism); if (std::abs (st) > 0.01f || std::abs (pr) > 0.004f) { if (! shifting) { std::fill (rot.begin(), rot.end(), 0.0f); shifting = true; } move (std::pow (2.0f, st / 12.0f), pr); } else shifting = false;
        if (locking || ch (scale) > 0) keepToScale();      // After Shift and Prism: shifted sounds land in the scale too

        // 4) Formant: the spectral envelope is shifted while the components stay in place
        if (const float f = v (formant); std::abs (f) > 0.01f)
        {
            constexpr int R = 10; double sum = 0; auto mag = [&] (int k) { return k < 0 || k >= B ? 0.0f : std::sqrt (std::norm (Y[0][(size_t) k]) + std::norm (Y[1][(size_t) k])); }; for (int k = 0; k < B; ++k) power[(size_t) k] = mag (k); auto pw = [&] (int k) { return k < 0 || k >= B ? 0.0f : power[(size_t) k]; };
            for (int k = -R; k < R; ++k) sum += pw (k); for (int k = 0; k < B; ++k) { sum += pw (k + R); envl[(size_t) k] = juce::jmax (0.0f, (float) sum) / (2 * R + 1) + 1.0e-7f; sum -= pw (k - R); }
            const float ir = std::pow (2.0f, -f / 12.0f); double e0 = 0, e1 = 0; for (int k = 0; k < B; ++k) { const float s = (float) k * ir; const int i = (int) s; const float t = s - (float) i, e = i + 1 < B ? dsp::mix (envl[(size_t) i], envl[(size_t) i + 1], t) : 0.0f, g = juce::jmin (8.0f, e / envl[(size_t) k]); e0 += power[(size_t) k] * power[(size_t) k]; e1 += (double) g * g * power[(size_t) k] * power[(size_t) k]; rotN[(size_t) k] = g; }
            const float nm = e1 > e0 ? (float) std::sqrt (e0 / e1) : 1.0f; for (size_t k = 0; k < (size_t) B; ++k) { Y[0][k] *= rotN[k] * nm; Y[1][k] *= rotN[k] * nm; }
        }
        // 5) Tilt: dB per octave around 1 kHz
        if (const float t = v (tilt); std::abs (t) > 0.02f) for (size_t k = 0; k < (size_t) B; ++k) { const float g = std::pow (10.0f, juce::jlimit (-24.0f, 12.0f, t * logF[k]) * 0.05f); Y[0][k] *= g; Y[1][k] *= g; }

        for (auto* y : { &Y[0], &Y[1] }) { (*y)[0] = (*y)[0].real(); (*y)[(size_t) B - 1] = (*y)[(size_t) B - 1].real(); } if (showing) publishOut();
        const C j (0, 1); for (int k = 0; k < B; ++k) { const C p = Y[0][(size_t) k], q = Y[1][(size_t) k]; spec[(size_t) k] = p + j * q; if (k > 0 && k < N / 2) spec[(size_t) (N - k)] = std::conj (p) + j * std::conj (q); }
        fft.perform (spec.data(), buf.data(), true); for (int i = 0; i < N; ++i) { const size_t k = (size_t) ((pos + i) & (N - 1)); const float w = win[(size_t) i] * (1.0f / 1.5f); ola[0][k] += buf[(size_t) i].real() * w; ola[1][k] += buf[(size_t) i].imag() * w; }
    }

    void Spectral::move (float ratio, float pr)
    {
        for (int k = 0; k < B; ++k) power[(size_t) k] = std::norm (Y[0][(size_t) k]) + std::norm (Y[1][(size_t) k]); for (int c = 0; c < 2; ++c) { std::copy (Y[c].begin(), Y[c].end(), X[c].begin()); std::fill (Y[c].begin(), Y[c].end(), C()); }
        auto isPeak = [&] (int k) { const float p = power[(size_t) k]; return p > 1.0e-12f && p > power[(size_t) k - 1] && p >= power[(size_t) k + 1] && (k < 2 || p > power[(size_t) k - 2]) && (k > B - 3 || p >= power[(size_t) k + 2]); };
        std::copy (rot.begin(), rot.end(), rotN.begin()); int from = 0, pk = -1; for (int k = 1; k < B - 1 && pk < 0; ++k) if (isPeak (k)) pk = k;
        while (pk >= 0)
        {
            int nx = -1; for (int k = pk + 1; k < B - 1; ++k) if (isPeak (k)) { nx = k; break; } int to = B - 1; if (nx > 0) { to = pk; for (int k = pk; k <= nx; ++k) if (power[(size_t) k] < power[(size_t) to]) to = k; }
            const size_t c = std::norm (X[0][(size_t) pk]) >= std::norm (X[1][(size_t) pk]) ? 0 : 1; const float fb = juce::jlimit ((float) pk - 1.5f, (float) pk + 1.5f, (float) pk + wrap (om[c][(size_t) pk] - twoPi * (float) ((pk * hop) & (N - 1)) / N) * (float) N / (twoPi * hop));
            const float nf = fb * ratio * std::pow (2.0f, pr * 0.5f * std::log2 (juce::jmax (0.5f, fb) * (float) sr / N / 200.0f)), df = nf - fb; const int di = juce::roundToInt (df); const float th = wrap (rot[(size_t) pk] + twoPi * hop / N * df); const C z = std::polar (1.0f, th + pi * (df - (float) di));
            for (int k = from; k <= to; ++k) { rotN[(size_t) k] = th; const int t = k + di; if (t > 0 && t < B) { Y[0][(size_t) t] += X[0][(size_t) k] * z; Y[1][(size_t) t] += X[1][(size_t) k] * z; } } from = to + 1; pk = nx;
        }
        rot.swap (rotN);
    }

    void Spectral::process (float* l, float* r, int n, const ChunkInfo&)
    {
        float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); dry.process (dl, dr, n); wet.to (v (mixp), n);
        for (int i = 0; i < n; ++i)
        {
            in[0][(size_t) pos] = l[i]; in[1][(size_t) pos] = r[i]; pos = (pos + 1) & (N - 1); if (++count >= hop) { count = 0; showing = feed.load (std::memory_order_relaxed) > 0 && ! showing; if (feed.load (std::memory_order_relaxed) > 0) feed.fetch_sub (hop, std::memory_order_relaxed); frame(); }
            const size_t k = (size_t) pos; const float w = wet.next(), a = ola[0][k], b = ola[1][k]; ola[0][k] = ola[1][k] = 0; l[i] = dsp::mix (dl[i], a, w); r[i] = dsp::mix (dr[i], b, w);
        }
    }

Module* makeSpectral() { return new Spectral(); }
