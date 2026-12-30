#pragma once
#include "Core.h"

// One-way, lock-free meter rings from the audio thread to the UI. One writer (audio), one reader (UI).
// The UI tops up 'feed' while it is visible; when the counter runs out the audio thread stops writing: a closed window or hidden card costs nothing.

// Scrolling graph: each column is the input peak, output peak and largest reduction within a fixed time
struct LiveTap
{
    static constexpr int kSize = 1024, kPerSecond = 120;      // columns in the ring; columns per second
    struct Column { std::atomic<float> in { 0 }, out { 0 }, cut { 0 }; };

    // --- UI ---
    void want (double sampleRate) { feed.store ((int) (sampleRate * 0.25), std::memory_order_relaxed); }
    juce::uint32 written() const { return head.load (std::memory_order_acquire); }
    const Column& at (juce::uint32 i) const { return ring[i & (kSize - 1)]; }

    // --- audio thread ---
    bool wanted() const { return feed.load (std::memory_order_relaxed) > 0; }
    static float peak (const float* l, const float* r, int n) { float p = 0; for (int i = 0; i < n; ++i) p = juce::jmax (p, std::abs (l[i]), std::abs (r[i])); return p; }
    void add (float inPeak, float outPeak, float cutDb, int n, double sampleRate)
    {
        a = juce::jmax (a, inPeak); b = juce::jmax (b, outPeak); c = juce::jmax (c, cutDb); feed.fetch_sub (n, std::memory_order_relaxed);
        if ((filled += n * kPerSecond) < sampleRate) return;
        filled -= (int) sampleRate; const auto h = head.load (std::memory_order_relaxed); auto& x = ring[h & (kSize - 1)];
        x.in.store (a, std::memory_order_relaxed); x.out.store (b, std::memory_order_relaxed); x.cut.store (c, std::memory_order_relaxed);
        head.store (h + 1, std::memory_order_release); a = b = c = 0;
    }

private:
    std::atomic<int> feed { 0 }; std::atomic<juce::uint32> head { 0 }; Column ring[kSize];
    float a = 0, b = 0, c = 0; int filled = 0;
};

// Oscilloscope: the last samples of the output
struct ScopeTap
{
    static constexpr int kSize = 1 << 15;                     // 0.68 s at 48 kHz, 0.17 s at 192 kHz: a few UI frames
    std::vector<std::atomic<float>> l = std::vector<std::atomic<float>> (kSize), r = std::vector<std::atomic<float>> (kSize);
    std::atomic<double> anchor { 0 }, perSample { 1.0 / 24000 };      // song position (beats) of sample i = anchor + i * perSample. Constant during steady playback, so there is no race

    void want (double sampleRate) { feed.store ((int) (sampleRate * 0.25), std::memory_order_relaxed); }
    juce::uint32 written() const { return head.load (std::memory_order_acquire); }

    bool wanted() const { return feed.load (std::memory_order_relaxed) > 0; }
    void add (const float* a, const float* b, int n, double startPpq, double beatsPerSample)
    {
        auto h = head.load (std::memory_order_relaxed); anchor.store (startPpq - h * beatsPerSample, std::memory_order_relaxed); perSample.store (beatsPerSample, std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++h) { l[h & (kSize - 1)].store (a[i], std::memory_order_relaxed); r[h & (kSize - 1)].store (b[i], std::memory_order_relaxed); }
        head.store (h, std::memory_order_release); feed.fetch_sub (n, std::memory_order_relaxed);
    }

private:
    std::atomic<int> feed { 0 }; std::atomic<juce::uint32> head { 0 };
};
