#include "Mseg.h"

static constexpr float kBend = 8.0f;      // bend 1 -> e^8

float Mseg::warp (float t, float bend)
{
    const float k = bend * kBend; return std::abs (k) < 0.01f ? t : (std::exp (k * t) - 1) / (std::exp (k) - 1);
}
float Mseg::bendFor (float mid)
{
    mid = juce::jlimit (0.0181f, 0.9819f, mid); return juce::jlimit (-1.0f, 1.0f, 2.0f * std::log ((1 - mid) / mid) / kBend);
}
float Mseg::value (const MsegPoint* p, int n, float x)
{
    if (n <= 0) return 0.5f; int i = 0; while (i + 1 < n && p[i + 1].x <= x) ++i; if (i + 1 >= n) return p[n - 1].y;
    const float w = p[i + 1].x - p[i].x, t = w > 1.0e-6f ? juce::jlimit (0.0f, 1.0f, (x - p[i].x) / w) : 1.0f; return p[i].y + (p[i + 1].y - p[i].y) * warp (t, p[i].bend);
}

void Mseg::set (Points in)
{
    auto fix = [] (float v, float lo, float hi, float bad) { return finiteBits (v) ? juce::jlimit (lo, hi, v) : bad; };
    if (in.size() < 2) in = preset (flat); if (in.size() > (size_t) maxPoints) { in[(size_t) maxPoints - 1] = in.back(); in.resize ((size_t) maxPoints); }
    float x = 0; for (auto& p : in) { p.x = juce::jmax (x, fix (p.x, 0, 1, x)); x = p.x; p.y = fix (p.y, 0, 1, 0.5f); p.bend = fix (p.bend, -1, 1, 0); }
    in.front().x = 0; in.back().x = 1; pts = std::move (in);

    const auto s = seq.load (std::memory_order_relaxed) + 1; auto& b = bank[s & 1u]; std::atomic_thread_fence (std::memory_order_release);      // if someone still reads this buffer they will see that the sequence number moved on
    b.count.store ((int) pts.size(), std::memory_order_relaxed); for (size_t i = 0; i < pts.size(); ++i) { b.x[i].store (pts[i].x, std::memory_order_relaxed); b.y[i].store (pts[i].y, std::memory_order_relaxed); b.bend[i].store (pts[i].bend, std::memory_order_relaxed); }
    seq.store (s, std::memory_order_release);
}
void Mseg::read (Reader& r) const noexcept
{
    for (int tries = 0; tries < 4; ++tries)      // if a new shape was published during the copy, read that one; limited attempts, no waiting
    {
        const auto s = seq.load (std::memory_order_acquire); if (s == r.seen) return; const auto& b = bank[s & 1u];
        MsegPoint t[maxPoints]; const int n = juce::jlimit (0, maxPoints, b.count.load (std::memory_order_relaxed)); for (int i = 0; i < n; ++i) t[i] = { b.x[i].load (std::memory_order_relaxed), b.y[i].load (std::memory_order_relaxed), b.bend[i].load (std::memory_order_relaxed) };
        std::atomic_thread_fence (std::memory_order_acquire); if (seq.load (std::memory_order_relaxed) != s) continue; std::copy (t, t + n, r.p); r.n = n; r.seen = s; return;
    }
}

juce::String Mseg::text (const Points& v)
{
    juce::StringArray a; for (auto& p : v) a.add (juce::String (p.x, 6) + " " + juce::String (p.y, 6) + " " + juce::String (p.bend, 6)); return a.joinIntoString (";");
}
juce::String Mseg::toText() const { return text (pts); }
const juce::String& Mseg::defaultText() { static const juce::String t = Mseg().toText(); return t; }
void Mseg::fromText (const juce::String& t)
{
    Points v; for (auto& s : juce::StringArray::fromTokens (t, ";", "")) { const auto f = juce::StringArray::fromTokens (s.trim(), " ", ""); if (f.size() == 3) v.push_back ({ f[0].getFloatValue(), f[1].getFloatValue(), f[2].getFloatValue() }); }
    set (v.size() < 2 ? preset (triangle) : v);
}

const char* Mseg::presetName (int i) { static const char* n[] { "Saw Down", "Ramp Up", "Pump / Sidechain", "Pluck", "Triangle", "Reset", "Sine", "Square" }; return n[juce::jlimit (0, (int) numPresets - 1, i)]; }
Mseg::Points Mseg::preset (int i)
{
    switch (i)
    {
        case sawDown: return { { 0, 1 }, { 1, 0 } };
        case rampUp:  return { { 0, 0 }, { 1, 1 } };
        case pump:    return { { 0, 0, 0 }, { 0.0625f, 0, -0.18f }, { 0.625f, 1, 0 }, { 1, 1 } };      // dip on the hit, then open up smoothly
        case pluck:   return { { 0, 1, -0.62f }, { 0.75f, 0, 0 }, { 1, 0 } };
        case flat:    return { { 0, 0.5f }, { 1, 0.5f } };
        case sine:    return { { 0, 0.5f, -0.2203f }, { 0.25f, 1, 0.2203f }, { 0.5f, 0.5f, -0.2203f }, { 0.75f, 0, 0.2203f }, { 1, 0.5f } };
        case square:  return { { 0, 1 }, { 0.5f, 1 }, { 0.5f, 0 }, { 1, 0 } };
        default:      return { { 0, 0 }, { 0.5f, 1 }, { 1, 0 } };
    }
}
