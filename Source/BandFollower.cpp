#include "BandFollower.h"

using namespace dsp;

namespace
{
constexpr float toNinety = 2.302585f;      // a one-pole filter covers 90 % of the way in 2.3 time constants: the knobs show that time
}

float BandFollower::detectorQ (float hz, float q, float maxQ)
{
    return juce::jlimit (0.3f, juce::jmax (0.7f, juce::jmin (maxQ, pi * hz * 0.007f)), q);
}

void BandFollower::set (const Settings& s, double sr)
{
    if (s.listen != now.listen || s.channel != now.channel) for (auto& f : filter) f.reset();
    now = s;

    const float stepMs = 1000.0f * stepLen / (float) sr;
    auto perStep = [&] (float ms) { return 1.0f - std::exp (-stepMs / juce::jmax (0.01f, ms)); };
    auto steps = [&] (float ms) { return juce::jmax (1, juce::roundToInt (ms / stepMs)); };

    if (s.listen != broadband) coef.set (tanHz (s.hz, sr), 1.0f / detectorQ (s.hz, s.q, s.maxQ));

    // Band-pass levels come without ripple; every other level needs a hold as long as half a wave of 45 Hz, or less when a shorter release is asked for
    const float wave = s.listen == bandPass ? 1.5f : 11.0f, held = s.autoRelease ? wave : juce::jmin (wave, s.releaseMs * 0.5f);
    holdLen = juce::jmax (1, steps (held) / (holdParts - 1));
    lowLen = steps (200.0f / (floorParts - 1));

    attack = perStep (s.attackMs / toNinety);
    release = perStep (s.autoRelease ? 6.0f : (s.releaseMs - held) / toNinety);
    rise = perStep (80); fall = perStep (90);
}

void BandFollower::reset()
{
    for (auto& f : filter) f.reset();
    std::fill (hold, hold + holdParts, 0.0f); std::fill (low, low + floorParts, 0.0f);
    power = lowNow = quick = slow = 0; filled = holdAt = holdCount = lowAt = lowCount = 0; level = -100; idle = true;
}

void BandFollower::step()
{
    hold[holdAt] = juce::jmax (hold[holdAt], power); power = 0; filled = 0;
    float top = 0; for (float x : hold) top = juce::jmax (top, x);
    if (++holdCount >= holdLen) { holdCount = 0; holdAt = (holdAt + 1) % holdParts; hold[holdAt] = 0; }

    level = 10.0f * std::log10 (top + 1.0e-10f);
    const float over = level - now.threshold, o = over <= -3 ? 0.0f : over >= 3 ? over : (over + 3) * (over + 3) / 12.0f;
    const float target = juce::jmin (std::abs (now.range), o * 0.8f);

    quick += (target - quick) * (target > quick ? attack : release);

    // Auto Release: a hit lets go at once; what has been held for longer than 200 ms builds a floor under it that lets go slowly
    if (now.autoRelease)
    {
        lowNow = juce::jmin (lowNow, target); float held = lowNow; for (float x : low) held = juce::jmin (held, x);
        if (++lowCount >= lowLen) { lowCount = 0; low[lowAt] = lowNow; lowAt = (lowAt + 1) % floorParts; lowNow = target; }
        slow += (held - slow) * (held > slow ? rise : fall);
    }
    else slow = 0;

    if (target <= 0) { if (quick < 0.004f) quick = 0; if (slow < 0.004f) slow = 0; }
}

float BandFollower::process (const float* l, const float* r, int n)
{
    idle = false; const int listen = now.listen; const float k2 = coef.k * coef.k;
    auto hear = [&] (int c, float x)
    {
        auto& f = filter[c]; f.tick (coef, x);
        if (listen == lowPass) return f.lp * f.lp;
        if (listen == highPass) return f.hp * f.hp;
        return juce::jmax (0.0f, k2 * (f.bp * f.bp - f.lp * f.hp));      // low-pass and high-pass are the quadrature of the band-pass: a steady tone gives a steady level
    };

    for (int i = 0; i < n; ++i)
    {
        float p; if (listen == broadband) p = juce::jmax (l[i] * l[i], r[i] * r[i]);
        else switch (now.channel)
        {
            case mid:   p = hear (0, 0.5f * (l[i] + r[i])); break;
            case side:  p = hear (0, 0.5f * (l[i] - r[i])); break;
            case left:  p = hear (0, l[i]); break;
            case right: p = hear (0, r[i]); break;
            default:    p = juce::jmax (hear (0, l[i]), hear (1, r[i])); break;
        }
        power = juce::jmax (power, p); if (++filled >= stepLen) step();
    }
    return std::copysign (juce::jmax (quick, slow), now.range);
}
