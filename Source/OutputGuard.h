#pragma once
#include "Core.h"

// Look-ahead limiter that also sees peaks between samples (true peak). 4x interpolation, 8x close to the peak
struct PeakGuard
{
    static constexpr int taps = 64, phases = 7, edge = 8;      // taps: coefficients per phase; edge: samples protected on each side of the peak
    void prepare (double sampleRate, float lookMs, float releaseMs);
    float process (float* l, float* r, int n);                 // returns the lowest gain
    int latency = 0;
private:
    float phase[phases][taps] {}; std::vector<float> hist[2], box, qv; std::vector<juce::int64> qt; DelayComp dly; double boxSum = 0; float fast = 1, slow = 1, relFast = 0, attSlow = 0, relSlow = 0;
    int look = 0, window = 0, w = 0, boxPos = 0, head = 0, tail = 0, mask = 0, quiet = 0; juce::int64 t = 0;
};

// Last protection of the master output. Memory is allocated in the constructor; when the mode changes the rack rebuilds the graph with a new object.
//   Soft Clip : soft saturation at 4x that leaves the sound alone below -4.5 dBFS; a short limiter catches the overshoot of downsampling
//   TP Limit  : the gain drops ahead of the peak, the output does not exceed -0.1 dBTP
struct OutputGuard : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<OutputGuard>;
    enum Mode { off, softClip, tpLimit };
    OutputGuard (int mode, double sampleRate);
    void process (float* l, float* r, int n);
    static juce::StringArray names() { return { "Off", "Soft Clip", "TP Limit" }; }

    const int mode; const double sampleRate; int latency = 0;
    std::atomic<float> reduction { 0 };             // for the UI: current reduction, dB (0..)
    float cutNow = 0;                               // audio thread: largest reduction in the last block

    // Delta: how a sound the protection does not touch would come out (same filters, same latency)
    void clearReference(); void reference (float* l, float* r, int n);
private:
    std::unique_ptr<juce::dsp::Oversampling<float>> over, mirror; PeakGuard peak; DelayComp late;
};
