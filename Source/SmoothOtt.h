#pragma once
#include "Dsp.h"

// The dynamics of one Multiband OTT band since 2.6; projects made before keep theirs (FxDynamics.cpp).
//
// The follower of 2.5 cut its boost from the raw sample: under a driven, loud signal the gain jumped between two samples and crackled.
// Here no state ever sees a single sample. The gain comes from followers and passes a 0.7 ms smoother (0.3 ms where it turns down, so a note after a gap is not late); what arrives faster than that is
// caught by a curve on the added part only, so the original sound always passes and the boost saturates softly on top of it.
struct SmoothOtt
{
    struct Shape { float downAt, upAt, attack, release; };                                                // thresholds in dB, one-pole coefficients
    struct Amount { const float *depth, *up, *down, *out; };                                              // one value per sample; out in dB
    struct Common { float snap, rise, fall, slew, duck; int part; explicit Common (double sampleRate); };

    void reset() { *this = SmoothOtt(); }
    void take (float levelDb);                                                                            // carries on from another follower's level
    float levelDb() const { return dsp::toDb (slow); }
    void process (float* l, float* r, int n, const Shape&, const Amount&, const Common&);

private:
    float held() const { return juce::jmax (top[0], top[1], juce::jmax (top[2], top[3])); }
    float slow = 0, fast = 0, boost = 0, body = 0, lift = 0, rest = 0; bool fresh = true;
    float top[4] {}; int at = 0, count = 0;      // peak of the last 12 to 16 ms: the boost must not grow back between two half waves
};
