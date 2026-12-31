#include "SmoothOtt.h"

using namespace dsp;

namespace
{
float amp (float d) { return std::exp (d * 0.115129255f); }

// Passes x up to knee, then bends towards top without reaching it
float bend (float x, float knee, float top) { return x <= knee ? x : knee + (top - knee) * std::tanh ((x - knee) / (top - knee)); }

// Smaller of the two without a corner; for a much smaller than b it is a itself, and 0 stays 0
float smoothMin (float a, float b)
{
    if (a <= 0 || b <= 0) return 0;
    const float q = a / b, q2 = q * q, q4 = q2 * q2;
    return a / std::sqrt (std::sqrt (std::sqrt (1 + q4 * q4)));
}

// Gain that lifts a peak p by m, with the added part limited: p + bend (p (m - 1))
float lifted (float p, float m, float knee, float top)
{
    const float add = p * (m - 1); return add <= knee ? m : 1 + bend (add, knee, top) / p;
}
}

SmoothOtt::Common::Common (double sr) : snap (timeCoef (0.5f, sr)), rise (timeCoef (40, sr)), fall (timeCoef (3, sr)), slew (timeCoef (0.7f, sr)), duck (timeCoef (0.3f, sr)), part (juce::jmax (1, juce::roundToInt (0.004 * sr))) {}

void SmoothOtt::take (float level)
{
    slow = fast = amp (level); boost = 0; body = juce::jlimit (0.0f, 1.0f, (level + 78) / 18); fresh = true;
}

void SmoothOtt::process (float* l, float* r, int n, const Shape& s, const Amount& a, const Common& t)
{
    const float knee = amp (s.upAt + 3), most = amp (s.upAt + 8);      // upward compression aims below upAt: at rest nothing reaches the knee
    for (int i = 0; i < n; ++i)
    {
        const float p = juce::jmax (std::abs (l[i]), std::abs (r[i])), up = a.up[i], dn = a.down[i], dep = a.depth[i];
        slow += (p - slow) * (p > slow ? s.attack : s.release); top[at] = juce::jmax (top[at], p); const float hold = held(); if (++count >= t.part) { count = 0; at = (at + 1) & 3; top[at] = 0; }
        fast += (hold - fast) * (hold > fast ? t.snap : s.release);

        // The followers settle a little below the peak; the offsets match the levels the older engines read
        const float e = toDb (juce::jmax (1.0e-5f, fast)) - 1.7f, d = toDb (juce::jmax (1.0e-5f, slow)) - 1.2f, open = juce::jlimit (0.0f, 1.0f, (e + 78) / 18);
        const float want = e < s.upAt ? juce::jmin (30.0f, (s.upAt - e) * 0.75f) * up * open : 0.0f;
        boost += (want - boost) * (want > boost ? t.rise : t.fall); 
        const float awake = juce::jlimit (0.0f, 1.0f, (d + 78) / 18); body += (awake - body) * (awake > body ? t.rise : t.fall);      // read without the peak hold: the make-up gain closes in a gap as early as it always did

        // When the level jumps, the boost may not lift it over the range upward compression works in
        const float room = s.upAt + 6 - e, space = room >= 3 ? room : room <= -3 ? 0.0f : (room + 3) * (room + 3) / 12;
        const float liftTo = smoothMin (boost, space) * dep, restTo = ((d > s.downAt ? (s.downAt - d) * 0.95f * dn : 0.0f) + 6 * dn * body) * dep;
        if (fresh) { fresh = false; lift = liftTo; rest = restTo; } else { lift += (liftTo - lift) * t.slew; rest += (restTo - rest) * (restTo < rest ? t.duck : t.slew); }

        const float f = lifted (p, amp (lift), knee, most), q = p * f, g = f * (rest > 0 ? lifted (q, amp (rest), 0.3f, 0.6f) : amp (rest)) * amp (a.out[i]);
        l[i] *= g; r[i] *= g;
    }
}
