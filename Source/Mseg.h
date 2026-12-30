#pragma once
#include "Core.h"

// A point: position and level 0..1; bend, the curvature towards the next point: -1 (fast first) .. 0 (straight) .. 1 (slow first)
struct MsegPoint { float x = 0, y = 0, bend = 0; };

// A drawable LFO shape. Edited on the message thread; read lock-free by the audio thread: a new shape goes into the free buffer and the sequence number moves on when it is done
class Mseg
{
public:
    static constexpr int maxPoints = 64; using Points = std::vector<MsegPoint>;
    Mseg() { set (preset (triangle)); }

    // --- message thread ---
    const Points& get() const { return pts; }
    void set (Points);                                   // clamps, sorts and publishes to the audio thread
    bool isDefault() const { return toText() == defaultText(); }
    juce::String toText() const; void fromText (const juce::String&);
    int grid = 16;                                       // Grid Snap: 4, 8, 16 or 0 (Off)
    float snap (float x) const { return grid > 0 ? std::round (x * (float) grid) / (float) grid : x; }

    enum Preset { sawDown, rampUp, pump, pluck, triangle, flat, sine, square, numPresets };
    static constexpr int numMenuPresets = 6;             // those shown in the right-click menu; the rest are for converting ready-made waves
    static const char* presetName (int); static Points preset (int);

    // --- maths ---
    static float warp (float t, float bend);             // 0..1 -> 0..1
    static float bendFor (float mid);                    // bend whose middle passes at height 'mid'
    static float value (const MsegPoint*, int n, float x);
    float valueAt (float x) const { return value (pts.data(), (int) pts.size(), x); }

    // --- audio thread ---
    struct Reader { MsegPoint p[maxPoints]; int n = 0; juce::uint32 seen = 0xffffffffu; float at (float x) const { return value (p, n, x); } };
    void read (Reader&) const noexcept;                  // while a write is under way it reads the previous complete shape

private:
    static const juce::String& defaultText(); static juce::String text (const Points&);
    struct Bank { std::atomic<int> count { 0 }; std::atomic<float> x[maxPoints] {}, y[maxPoints] {}, bend[maxPoints] {}; };
    Points pts; std::atomic<juce::uint32> seq { 0 }; Bank bank[2];      // published buffer: bank[seq & 1]
};
