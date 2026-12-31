#include "TimeShaper.h"

using namespace dsp;

//============================================================================== ready-made patterns
namespace
{
constexpr double kBrake = 0.245421;      // (1 - e^-4) / 4: at this height a curve with bend 0.5 gives a record that comes to a full stop
struct Shape
{
    Mseg::Points v;
    Shape& to (double x0, double y0, double x1, double y1, double bend = 0)
    {
        if (! v.empty() && std::abs (v.back().x - x0) < 1.0e-6 && std::abs (v.back().y - y0) < 1.0e-6) v.back().bend = (float) bend; else v.push_back ({ (float) x0, (float) y0, (float) bend }); v.push_back ({ (float) x1, (float) y1, 0 }); return *this;
    }
    // Reads between x0..x1 starting at point 'pos' of the loop at speed 'rate'
    Shape& play (double x0, double x1, double pos, double rate = 1) { return to (x0, x0 - pos, x1, x1 - pos - rate * (x1 - x0)); }
    // Back and forth over the source (from): sine motion, 'speed' at its fastest
    Shape& scratch (double x0, double w, double from, double speed, int pts) { auto lag = [&] (double t) { return x0 + t * w - from - speed * w / juce::MathConstants<double>::pi * 0.5 * (1 - std::cos (juce::MathConstants<double>::twoPi * t)); }; for (int k = 0; k < pts; ++k) to (x0 + w * k / pts, lag ((double) k / pts), x0 + w * (k + 1) / pts, lag ((double) (k + 1) / pts)); return *this; }
};
Mseg::Points repeats (int n) { Shape s; for (int k = 0; k < n; ++k) s.play ((double) k / n, (double) (k + 1) / n, 0); return s.v; }
Mseg::Points order (std::initializer_list<int> src) { Shape s; const double n = (double) src.size(); int k = 0; for (int from : src) { s.play (k / n, (k + 1) / n, from / n); ++k; } return s.v; }
// The same shape on every beat
template <typename F> Mseg::Points each (int n, F&& f) { Shape s; for (int k = 0; k < n; ++k) f (s, (double) k / n, 1.0 / n); return s.v; }
Mseg::Points gate (std::initializer_list<int> steps, double duty) { Shape s; const double w = 1.0 / (double) steps.size(); int k = 0; for (int on : steps) { const double x = k++ * w; if (on == 2) s.to (x, 1, x + w, 1); else if (on == 1) s.to (x, 1, x + w * duty, 1).to (x + w * duty, 0, x + w, 0); else s.to (x, 0, x + w, 0); } return s.v; }

std::vector<TimeShaper::Pattern> makeTime()
{
    const char *slow = "Half-Speed & Slowdown", *stut = "Stutter & Glitch", *vinyl = "Vinyl & Scratch", *rev = "Reverse"; std::vector<TimeShaper::Pattern> p; auto add = [&] (const char* n, const char* g, int len, Mseg::Points v) { p.push_back ({ n, g, len, std::move (v) }); };
    add ("None", "", 1, TimeShaper::flat (TimeShaper::time));
    add ("Half-Speed 1/2 Bar", slow, 0, Shape().play (0, 1, 0, 0.5).v); add ("Half-Speed 1 Bar", slow, 1, Shape().play (0, 1, 0, 0.5).v); add ("Half-Speed 2 Bar", slow, 2, Shape().play (0, 1, 0, 0.5).v);
    add ("Triplet Slow", slow, 1, Shape().play (0, 1, 0, 2.0 / 3).v); add ("Quarter-Speed 1 Bar", slow, 1, Shape().play (0, 1, 0, 0.25).v); add ("Drop-In Half", slow, 1, Shape().play (0, 0.5, 0).play (0.5, 1, 0.5, 0.5).v); add ("Slow & Catch-Up", slow, 1, Shape().play (0, 0.5, 0, 0.5).play (0.5, 1, 0.25, 1.5).v);

    add ("1/4 Repeat", stut, 1, repeats (4)); add ("1/8 Repeat", stut, 0, repeats (4)); add ("1/16 Repeat", stut, 0, repeats (8)); add ("1/32 Repeat", stut, 0, repeats (16)); add ("Triplet Stutter", stut, 0, repeats (6));
    { Shape s; for (int k = 0; k < 8; ++k) s.play (k / 8.0, (k + 1) / 8.0, 0, std::pow (2.0, k / 7.0)); add ("Pitch-Up Stutter", stut, 1, s.v); }
    { Shape s; double x = 0; for (double w : { 0.25, 0.25, 0.125, 0.125, 0.0625, 0.0625, 0.0625, 0.0625 }) { s.play (x, x + w, 0); x += w; } add ("Stutter Build", stut, 1, s.v); }
    add ("Glitch Chop", stut, 1, order ({ 0, 0, 2, 3, 0, 5, 5, 3, 8, 8, 8, 6, 12, 5, 12, 12 })); add ("Beat Juggle", stut, 1, order ({ 0, 1, 0, 3, 2, 3, 6, 2 }));

    add ("1/2 Bar Brake", vinyl, 1, Shape().play (0, 0.5, 0).to (0.5, 0, 1, 0.5 * kBrake, 0.5).v); add ("1 Bar Brake", vinyl, 1, Shape().to (0, 0, 1, kBrake, 0.5).v); add ("Spin-Up", vinyl, 1, Shape().to (0, 0.10, 0.25, 0.20, -0.28).to (0.25, 0.20, 0.5, 0, 0.12).to (0.5, 0, 1, 0).v);
    { Shape s; for (int k = 0; k < 4; ++k) s.scratch (k * 0.25, 0.25, 0, 1.35, 14); add ("Baby Scratch", vinyl, 0, s.v); }
    { Shape s; s.play (0, 0.5, 0); for (int k = 0; k < 4; ++k) s.scratch (0.5 + k * 0.125, 0.125, 0.375, 2.2, 14); add ("Scratch Fill", vinyl, 1, s.v); }
    add ("Backspin", vinyl, 1, Shape().play (0, 0.75, 0).to (0.75, 0, 1, 0.6, -0.2).v);
    { Shape s; const double tau = juce::MathConstants<double>::twoPi; auto y = [&] (double x) { return 0.0064 * (1 - std::cos (tau * 2 * x)); }; for (int k = 0; k < 48; ++k) s.to (k / 48.0, y (k / 48.0), (k + 1) / 48.0, y ((k + 1) / 48.0)); add ("Turntable Wobble", vinyl, 1, s.v); }

    add ("1/4 Reverse", rev, 0, Shape().play (0, 0.5, 0, -1).play (0.5, 1, 0.5, -1).v); add ("1/2 Bar Reverse", rev, 1, Shape().play (0, 0.5, 0, -1).play (0.5, 1, 0.5, -1).v); add ("1 Bar Reverse", rev, 2, Shape().play (0, 0.5, 0, -1).play (0.5, 1, 0.5, -1).v); add ("Reverse Tail", rev, 1, Shape().play (0, 0.75, 0).play (0.75, 1, 0.75, -1).v);
    { Shape s; s.play (0, 0.5, 0, -1); for (int k = 0; k < 8; ++k) s.play (0.5 + k / 16.0, 0.5 + (k + 1) / 16.0, 0); add ("Reverse + Stutter", rev, 1, s.v); }
    return p;
}
std::vector<TimeShaper::Pattern> makeVolume()
{
    const char *side = "Sidechain", *chop = "Gates & Chops", *swell = "Swell & Tremolo"; std::vector<TimeShaper::Pattern> p; auto add = [&] (const char* n, const char* g, int len, Mseg::Points v) { p.push_back ({ n, g, len, std::move (v) }); };
    add ("None", "", 1, TimeShaper::flat (TimeShaper::volume));
    add ("4-on-the-Floor Pump", side, 1, each (4, [] (Shape& s, double x, double w) { s.to (x, 0.05, x + 0.12 * w, 0.05).to (x + 0.12 * w, 0.05, x + 0.78 * w, 1, -0.18).to (x + 0.78 * w, 1, x + w, 1); }));
    add ("Heavy Duck", side, 1, each (4, [] (Shape& s, double x, double w) { s.to (x, 0, x + 0.30 * w, 0).to (x + 0.30 * w, 0, x + w, 1, 0.12); })); add ("Half-Time Pump", side, 1, each (2, [] (Shape& s, double x, double w) { s.to (x, 0, x + 0.08 * w, 0).to (x + 0.08 * w, 0, x + 0.7 * w, 1, -0.12).to (x + 0.7 * w, 1, x + w, 1); }));
    add ("Offbeat Bounce", side, 1, each (4, [] (Shape& s, double x, double w) { s.to (x, 0.1, x + 0.5 * w, 1, 0.3).to (x + 0.5 * w, 1, x + w, 0.1, -0.1); }));

    add ("Tight 1/8 Gate", chop, 1, gate ({ 1, 1, 1, 1, 1, 1, 1, 1 }, 0.45)); add ("1/16 Trance Gate", chop, 1, gate ({ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, 0.55)); add ("Triplet Gate", chop, 1, gate ({ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, 0.6)); add ("3-3-2 Gate", chop, 1, gate ({ 2, 1, 0, 2, 1, 0, 2, 1, 2, 1, 0, 2, 1, 0, 2, 1 }, 0.6));
    add ("Syncopated Hyperpop Chop", chop, 1, gate ({ 1, 1, 0, 1, 0, 1, 2, 0, 1, 0, 1, 1, 0, 2, 1, 1 }, 0.7)); add ("Broken Chop", chop, 2, gate ({ 2, 2, 1, 0, 1, 0, 2, 1, 0, 1, 1, 0, 1, 1, 1, 1 }, 0.5));

    add ("Fade-In Swell", swell, 1, Shape().to (0, 0, 1, 1, 0.25).v); add ("1/8 Tremolo", swell, 1, each (8, [] (Shape& s, double x, double w) { s.to (x, 1, x + 0.25 * w, 0.55, 0.22).to (x + 0.25 * w, 0.55, x + 0.5 * w, 0.1, -0.22).to (x + 0.5 * w, 0.1, x + 0.75 * w, 0.55, 0.22).to (x + 0.75 * w, 0.55, x + w, 1, -0.22); }));
    return p;
}
ParamDef list (const char* id, const char* name, int which, const char* swap)
{
    juce::StringArray n, g; for (auto& p : TimeShaper::patterns (which)) { n.add (p.name); g.add (p.group); } auto d = P::choice (id, name, n, 0).alt (swap, { "Custom (draw)" }); d.choiceGroups = g; return d;
}
} // namespace

const std::vector<TimeShaper::Pattern>& TimeShaper::patterns (int w) { static const std::vector<Pattern> t = makeTime(), v = makeVolume(); return w == time ? t : v; }

//==============================================================================
TimeShaper::TimeShaper()
{
    const juce::StringArray len { "Pattern", "1/2 Bar", "1 Bar", "2 Bar", "4 Bar" };
    add (list ("tpat", "Time Pattern", time, "tcus")); add (P::choice ("tlen", "Time Length", len, 0)); add (P::pct ("tmix", "Time Mix", 1)); add (list ("vpat", "Vol Pattern", volume, "vcus")); add (P::choice ("vlen", "Vol Length", len, 0)); add (P::pct ("vmix", "Vol Mix", 1));
    add (P::toggle ("tcus", "Draw Time", false).hide()); add (P::toggle ("vcus", "Draw Volume", false).hide()); for (int w = 0; w < 2; ++w) { curve[w].set (flat (w)); curve[w].grid = 16; }
}
void TimeShaper::makeCustom (int w)
{
    if (custom (w)) return; curve[w].set (pattern (w).pts); native[w] = pattern (w).len; auto* p = params[w == time ? tcus : vcus].get(); if (p->onUserToggle) p->onUserToggle(); p->setBase (1);
}
void TimeShaper::saveExtra (juce::ValueTree& t) const
{
    static const char* id[] { "tcurve", "vcurve" }; for (int w = 0; w < 2; ++w)
    {
        const juce::String s (id[w]); Mseg clean; clean.set (flat (w)); const auto text = curve[w].toText(); if (custom (w) || text != clean.toText()) { t.setProperty (s, text, nullptr); t.setProperty (s + "Len", native[w].load(), nullptr); } if (curve[w].grid != 16) t.setProperty (s + "Grid", curve[w].grid, nullptr);
    }
}
void TimeShaper::loadExtra (const juce::ValueTree& t)
{
    static const char* id[] { "tcurve", "vcurve" }; for (int w = 0; w < 2; ++w)
    {
        const juce::String s (id[w]); if (t.hasProperty (s)) { const auto text = t[s].toString(); if (text != curve[w].toText()) curve[w].fromText (text); } else curve[w].set (flat (w)); native[w] = juce::jlimit (0, 3, (int) t.getProperty (s + "Len", 1)); const int g = (int) t.getProperty (s + "Grid", 16); curve[w].grid = g == 0 || g == 4 || g == 8 ? g : 16;
    }
}

void TimeShaper::init() { Kernel::table(); patterns (0); for (auto& x : d) x.prepare ((int) (16.5 * sr)); dry.setLength (LAT); }
void TimeShaper::clear() { valid = 0; dry.reset(); lagA = lagB = seen = LAT; rateA = rateB = rateN = 1; mode = age = 0; cold = true; landed = false; still = slew = gain = 1; phase[0] = phase[1] = -1; }      // the ring buffer is not cleared: 'valid' hides old sound

double TimeShaper::Cursor::at (double x)
{
    if (n <= 0) return 0; if (i + 1 >= n || x < (double) p[i].x) i = 0; while (i + 1 < n && (double) p[i + 1].x <= x) ++i; if (i + 1 >= n) return p[n - 1].y;
    const double a = p[i].y, s = (double) p[i + 1].y - a; if (juce::exactlyEqual (s, 0.0)) return a; const double w = (double) p[i + 1].x - (double) p[i].x, t = w > 1.0e-9 ? (x - (double) p[i].x) / w : 1.0, k = (double) p[i].bend * 8; return a + s * (std::abs (k) < 0.01 ? t : std::expm1 (k * t) / std::expm1 (k));
}
void TimeShaper::read (double lag, double rate, float& a, float& b) const
{
    a = b = 0; const float s = (float) std::abs (rate); if (s <= 1.0f && std::abs (lag - std::round (lag)) < 1.0e-6) { const int i = (int) std::round (lag); if (i < valid) { a = d[0].at (i); b = d[1].at (i); } return; }
    const float c = Kernel::scale (s); if (lag + 8 / c + 1 < valid) Kernel::read (lag, c, 0, [&] (int i, float w) { a += d[0].at (i) * w; b += d[1].at (i) * w; }); else Kernel::read (lag, c, 0, [&] (int i, float w) { if (i < valid) { a += d[0].at (i) * w; b += d[1].at (i) * w; } });
}

void TimeShaper::process (float* l, float* r, int n, const ChunkInfo& ci)
{
    // Position: locked to the value the host gives, but the rounding jitter between blocks does not reach the read head
    const double spb = ci.samplesPerBeat(), err = (ci.ppq - beat) * spb; if (cold || std::abs (err) > 64) beat = ci.ppq; else beat += (ci.ppq - beat) * 0.1; cold = false;
    double loop[2]; for (int w = 0; w < 2; ++w)
    {
        const bool mine = on (w == time ? tcus : vcus); const auto& p = patterns (w)[(size_t) ch (w == time ? tpat : vpat)]; if (mine) curve[w].read (own[w]); const auto* q = mine ? own[w].p : p.pts.data(); const int k = mine ? own[w].n : (int) p.pts.size();
        if (w == time) { now.set (q, k); ahead.set (q, k); } else vol.set (q, k); const int len = ch (w == time ? tlen : vlen); loop[w] = beats (len > 0 ? len - 1 : mine ? native[w].load (std::memory_order_relaxed) : p.len);
    }
    for (int i = 0; i < n; ++i) { d[0].push (l[i]); d[1].push (r[i]); } valid = juce::jmin (d[0].size(), valid + n); dry.process (l, r, n);

    // --- Time ---
    const float m0 = wet.cur, m1 = v (tmix); wet.to (m1, n); const bool heard = m0 > 0 || m1 > 0 || wet.cur > 0; if (! heard) { lagA = seen = LAT; mode = 0; rateA = 1; }
    if (heard && (! now.isFlat (0) || mode != 0 || lagA > LAT + 1.0e-9))
    {
        const int F = juce::jmax (16, (int) (0.0035 * sr)); const double size = loop[time] * spb, maxLag = d[0].size() - 160, jump = 10; const float slow = timeCoef (3, sr);
        auto lagAt = [&] (Cursor& c, double q) { double x = q / loop[time]; x -= std::floor (x); return juce::jmin (maxLag, LAT + c.at (x) * size); };
        for (int i = 0; i < n; ++i)
        {
            const double q = beat + (i - LAT) / spb, lag = lagAt (now, q), next = lagAt (ahead, q + F / spb), step = lag - lagA;
            if (std::abs (step) <= jump) { if (! landed) rateA = 1 - step; lagA = lag; landed = false; }
            else if (mode == 0) { mode = 2; age = 0; rateB = rateA; lagB = lagA; lagA = lag; rateA = 1; landed = false; }      // unexpected jump (pattern changed, FL went back to the start): the old head fades out at the same speed
            else lagA += 1 - rateA;
            if (mode == 2) lagB += 1 - rateB; else if (mode == 1 && age == 1 && std::abs (next - seen) <= jump) rateN = 1 - (next - seen);
            if (mode == 0 && std::abs (next - seen) > jump) { mode = 1; age = 0; lagB = next; rateB = rateN = 1; } seen = next;
            lagA = juce::jlimit ((double) LAT, maxLag, lagA); lagB = juce::jlimit ((double) LAT, maxLag, lagB);

            // A stopped record makes no sound: the level falls as the speed approaches zero
            const int back = n - 1 - i; float a, b; read (lagA + back, rateA, a, b); still += (juce::jmin (1.0f, 14.0f * (float) std::abs (rateA)) - still) * slow; a *= still; b *= still;
            if (mode != 0)
            {
                float x, y; read (lagB + back, rateB, x, y); const float w0 = fade ((float) (age + 1) / (float) F), w = mode == 1 ? w0 : 1 - w0; a += (x - a) * w; b += (y - b) * w;
                if (++age >= F) { if (mode == 1) { lagA = lagB; rateA = rateN; landed = true; still = 1; } mode = 0; }
            }
            const float w = wet.next(); l[i] += (a - l[i]) * w; r[i] += (b - r[i]) * w;
        }
    }
    wet.set (m1);

    // --- Volume ---
    const float vm = v (vmix); if (gain != 1.0f || slew != 1.0f || (vm > 0 && ! vol.isFlat (1)))
    {
        const float maxStep = 1.0f / (0.002f * (float) sr), round = timeCoef (0.25f, sr);
        for (int i = 0; i < n; ++i) { double x = (beat + (i - LAT) / spb) / loop[volume]; x -= std::floor (x); const float t = 1 - vm * (1 - (float) vol.at (x)); slew += juce::jlimit (-maxStep, maxStep, t - slew); gain += (slew - gain) * round; l[i] *= gain; r[i] *= gain; }
        if (std::abs (gain - 1) < 1.0e-5f && slew == 1.0f) gain = 1;
    }
    for (int w = 0; w < 2; ++w) { double x = (beat - LAT / spb) / loop[w]; phase[w].store ((float) (x - std::floor (x)), std::memory_order_relaxed); } beat += n / spb;
}

Module* makeTimeShaper() { return new TimeShaper(); }
