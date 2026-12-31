#pragma once
#include "Dsp.h"

// Level detector of a dynamic Pro EQ band since 2.6. Older projects keep the one in ProEq::detect.
//
// The old detector smoothed the level itself on a linear scale: a kick 20 dB over the threshold had to fall all those 20 dB first, and a
// sidechain went through a filter as narrow as the band, which rings for a quarter of a second at 60 Hz. Here the level is read without
// ripple, the wanted gain is worked out from it, and only that gain is smoothed, in dB: the time on the knob is the time the band takes.
struct BandFollower
{
    enum Listen { broadband, bandPass, lowPass, highPass };      // broadband: no filter at all
    enum Side { both, mid, side, left, right };
    struct Settings { bool autoRelease = true; int listen = bandPass, channel = both; float attackMs = 10, releaseMs = 120, threshold = -24, range = -6, hz = 1000, q = 1, maxQ = 12; };

    void set (const Settings&, double sampleRate);
    void reset();
    bool resting() const { return idle; }
    float process (const float* l, const float* r, int n);       // current gain change in dB, with the sign of Range

    float level = -100;                                          // what is compared with the threshold, dB
    static float detectorQ (float hz, float q, float maxQ);      // narrow filters ring for Q / (pi f): limited so that this stays below about 7 ms

private:
    static constexpr int stepLen = 8, holdParts = 6, floorParts = 4;
    void step();

    Settings now; dsp::SvfCoef coef; dsp::SvfState filter[2];
    float power = 0; int filled = 0;                             // peak of the step being filled
    float hold[holdParts] {}; int holdAt = 0, holdCount = 0, holdLen = 1;                // the level bridges the gap between two half waves
    float low[floorParts] {}, lowNow = 0; int lowAt = 0, lowCount = 0, lowLen = 1;       // smallest target of the last 200 ms: what was held, not hit
    float quick = 0, slow = 0, attack = 1, release = 1, rise = 1, fall = 1; bool idle = true;
};
