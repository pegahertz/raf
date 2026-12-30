#pragma once
#include "Dsp.h"

// The two filters of ITU-R BS.1770: high shelf and low cut
inline void kWeighting (double rate, dsp::Biquad& shelf, dsp::Biquad& high)
{
    const double pi = juce::MathConstants<double>::pi;
    { const double K = std::tan (pi * 1681.974450955533 / rate), Q = 0.7071752369554196, V = std::pow (10.0, 3.999843853973347 / 20), B = std::pow (V, 0.4996667741545416), a0 = 1 + K / Q + K * K;
      shelf.norm ((float) (V + B * K / Q + K * K), (float) (2 * (K * K - V)), (float) (V - B * K / Q + K * K), (float) a0, (float) (2 * (K * K - 1)), (float) (1 - K / Q + K * K)); }
    { const double K = std::tan (pi * 38.13547087602444 / rate), Q = 0.5003270373238773, a0 = 1 + K / Q + K * K; high.norm ((float) a0, (float) (-2 * a0), (float) a0, (float) a0, (float) (2 * (K * K - 1)), (float) (1 - K / Q + K * K)); }
}

// Master Match: on request collects the K-weighted power of the clean input and the output for ~0.75 s and returns the difference as one number. It is not a running AGC.
// start / cancel are called from the message thread, add from the audio thread; only atomics between them. Costs one atomic read while off
struct LoudnessMatch
{
    enum State { idle, listening, done, silent };
    std::atomic<int> state { idle }; std::atomic<float> result { 0 };      // result: dB to add to the output

    void prepare (double rate) { sr = rate; for (int c = 0; c < 4; ++c) kWeighting (rate, shelf[c], high[c]); state = idle; }
    void start() { restart.store (true); state.store (listening, std::memory_order_release); }
    void cancel() { state.store (idle); }
    bool wanted() const { return state.load (std::memory_order_acquire) == listening; }

    void add (const float* il, const float* ir, const float* ol, const float* orr, int n)
    {
        if (restart.exchange (false)) { for (int c = 0; c < 4; ++c) { shelf[c].reset(); high[c].reset(); } a = b = dry = wet = 0; count = settle = heard = gap = total = 0; }
        const float* ch[4] { il, ir, ol, orr }; const int win = juce::roundToInt (0.01 * sr);
        for (int o = 0; o < n;)
        {
            const int k = juce::jmin (n - o, win - count); for (int c = 0; c < 4; ++c) { double e = 0; auto &s = shelf[c], &h = high[c]; for (int i = o; i < o + k; ++i) { const float y = h.tick (s.tick (ch[c][i])); e += y * y; } (c < 2 ? a : b) += e; }
            o += k; count += k; if (count < win) continue;
            // A 10 ms window is done. Input above -55 dBFS counts as sound; tails between hits count too, long silence does not
            const double x = a / (2.0 * count), y = b / (2.0 * count); total += count; count = 0; a = b = 0; if (! finiteBits ((float) (x + y))) { for (int c = 0; c < 4; ++c) { shelf[c].reset(); high[c].reset(); } continue; }
            if (settle < 5) { ++settle; continue; } const bool active = x > 3.16e-6; gap = active ? 0 : gap + win; if (active) heard += win; if (heard > 0 && gap < 0.4 * sr) { dry += x; wet += y; }
            if (heard < 0.75 * sr && total < 2.5 * sr) continue;
            const bool ok = heard > 0.15 * sr && wet > dry * 1.0e-6; if (ok) result.store ((float) (10 * std::log10 (dry / wet))); int was = listening; state.compare_exchange_strong (was, ok ? done : silent); return;
        }
    }
private:
    dsp::Biquad shelf[4], high[4]; double sr = 44100, a = 0, b = 0, dry = 0, wet = 0; int count = 0, settle = 0, heard = 0, gap = 0, total = 0; std::atomic<bool> restart { false };
};

// Auto Gain: compares the K-weighted (ITU-R BS.1770) mean power of input and output and brings the output to the input's level.
// The measurement is slow (1.5 s) and works on the ratio so that it does not pump: when the input rises and falls the gain stays, only the difference the effect adds is corrected.
// If the output jumps (a knob was turned up quickly) a 0.4 s and then a 50 ms fast measurement steps in. Does nothing while off.
struct AutoGain
{
    static constexpr float maxDb = 24.0f, minDb = -48.0f;      // at most +24 dB of boost: an effect that is almost silent does not blow up
    void prepare (double rate)
    {
        sr = rate; for (int c = 0; c < 4; ++c) kWeighting (rate, shelf[c], high[c]); reset();
    }
    void reset() { restart(); g = 1; }

    // The returned factor is the gain to apply to the output at the end of this chunk.  trim: target difference from the input
    float update (const float* il, const float* ir, const float* ol, const float* orr, int n, bool on, float trim = 1.0f)
    {
        if (! on) { if (g == 1.0f) return 1.0f; const float d = 1 - std::exp (-(float) n / (0.03f * (float) sr)); g += (1 - g) * d; if (std::abs (g - 1) < 1.0e-4f) g = 1; restart(); return g; }
        if (seen < 0) { seen = 0; for (auto& x : shelf) x.reset(); for (auto& x : high) x.reset(); }
        double a = 0, b = 0; const float* ch[4] { il, ir, ol, orr };
        for (int c = 0; c < 4; ++c) { double e = 0; auto &s = shelf[c], &h = high[c]; for (int i = 0; i < n; ++i) { const float y = h.tick (s.tick (ch[c][i])); e += y * y; } (c < 2 ? a : b) += e; } a /= n; b /= n;
        if (! finiteBits ((float) b)) { restart(); return g; }
        if (a > 1.0e-7 || b > 1.0e-7)      // in silence the last value is kept
        {
            seen += n; const double dt = n / sr, slow = juce::jmax (dt / 1.5, (double) n / seen), quick = juce::jmax (dt / 0.4, (double) n / seen); in[0] += (a - in[0]) * slow; out[0] += (b - out[0]) * slow; in[1] += (a - in[1]) * quick; out[1] += (b - out[1]) * quick; const double flash = juce::jmax (dt / 0.05, (double) n / seen); in[2] += (a - in[2]) * flash; out[2] += (b - out[2]) * flash;
        }
        if (seen < 0.02 * sr || in[0] < 1.0e-8 || out[0] < 1.0e-10) return g;
        auto ratio = [&] (int k) { return 10.0f * (float) std::log10 (juce::jmax (1.0e-12, in[k]) / juce::jmax (1.0e-12, out[k])); }; // The last limit follows the long-term input level: it does not act on the tails of hits, only when the output really rises
        const float limit = 10.0f * (float) std::log10 (juce::jmax (1.0e-12, in[0], in[2]) / juce::jmax (1.0e-12, out[2])) + 3.0f, t = juce::jlimit (minDb, maxDb, juce::jmin (ratio (0), ratio (1) + 5.0f, limit) + dsp::toDb (trim));
        const float now = dsp::toDb (g), tau = t < now - 3 ? 0.02f : 0.12f; g = std::pow (10.0f, 0.05f * (now + (t - now) * (1 - std::exp (-(float) n / (tau * (float) sr))))); return g;
    }
    float gain() const { return g; }

private:
    void restart() { seen = -1; for (int k = 0; k < 3; ++k) in[k] = out[k] = 0; }
    dsp::Biquad shelf[4], high[4]; double sr = 44100, seen = -1, in[3] {}, out[3] {}; float g = 1;
};
