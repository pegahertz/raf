#include "FxBase.h"

using namespace dsp;

// A variable-speed read head on a ring buffer: pitch changes with speed (true re-pitch).
// As the head drifts away from the live sound it is realigned once per Window; when playing fast it catches up at the end of the window.
namespace
{
struct TimeTape : Fx
{
    enum { speed, glide, window, stop, stopTime, rev, stutter, sdiv, mixp };
    static constexpr int LAT = 40; using Kernel = Sinc<8>;      // LAT: look-ahead of the sinc kernel at 4x speed

    DelayLine d[2]; DelayComp dry; double lagA = LAT, lagB = LAT, anchor = LAT, fresh = 0; float xf = 1, sp = -1, env = 1, rateB = 1; bool wasStut = false, wasRev = false, hold = false; juce::int64 lastWin = 0, lastSt = 0;
    TimeTape()
    {
        add (P::log ("speed", "Speed", 0.25f, 4, 1, "x")); add (P::log ("glide", "Pitch Glide", 1, 3000, 60, "ms")); add (P::div ("win", "Window", 5)); add (P::toggle ("stop", "Tape Stop", false)); add (P::log ("stime", "Stop Time", 30, 4000, 600, "ms"));
        add (P::toggle ("rev", "Reverse", false)); add (P::toggle ("stut", "Stutter", false)); add (P::div ("sdiv", "Stut Len", 14)); add (P::pct ("mix", "Mix", 1));
    }
    int latency() const override { return LAT; }
    void init() override { Kernel::table(); for (auto& x : d) x.prepare ((int) (12 * sr)); dry.setLength (LAT); }
    void clear() override { for (auto& x : d) x.reset(); dry.reset(); lagA = lagB = anchor = LAT; fresh = 0; xf = 1; sp = -1; env = 1; wasStut = wasRev = hold = false; lastWin = lastSt = std::numeric_limits<juce::int64>::min(); }

    void read (double lag, float rate, float& a, float& b) const
    {
        if (rate <= 1.0f && std::abs (lag - std::round (lag)) < 1.0e-9) { const int i = (int) std::round (lag); a = d[0].at (i); b = d[1].at (i); return; }
        a = b = 0; Kernel::read (lag, Kernel::scale (rate), 0, [&] (int i, float w) { a += d[0].at (i) * w; b += d[1].at (i) * w; });
    }
    void jump (double to, float oldRate) { if (std::abs (to - lagA) < 0.01) return; lagB = lagA; rateB = oldRate; lagA = to; xf = 0; }

    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        const double spb = ci.samplesPerBeat(), wb = SyncDiv::beats (ch (window)), sb = SyncDiv::beats (ch (sdiv)), maxLag = d[0].size() - 128; const float target = v (speed), gl = timeCoef (v (glide), sr), dn = 1.0f / (v (stopTime) * 0.001f * (float) sr); if (sp < 0) sp = target;
        const bool st = on (stop), rv = on (rev), sts = on (stutter); wet.to (v (mixp), n); const float fade = 1.0f / (0.006f * (float) sr); float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); dry.process (dl, dr, n);
        for (int i = 0; i < n; ++i)
        {
            const double q = ci.ppq + i / spb; const auto wi = (juce::int64) std::floor (q / wb + 1.0e-9), si = (juce::int64) std::floor (q / sb + 1.0e-9); if (! hold) { d[0].push (l[i]); d[1].push (r[i]); }
            sp += (target - sp) * gl; if (std::abs (target - sp) < 1.0e-5f) sp = target; env = juce::jlimit (0.0f, 1.0f, env + (st ? -dn : 3 * dn));
            const float mag = sp * env, rate = rv ? -mag : mag; const double wrote = hold ? 0.0 : 1.0; lagA += wrote - rate; lagB += wrote - rateB; anchor += wrote; fresh += wrote;

            if (sts)
            {
                if (! wasStut) { wasStut = true; lastSt = si; anchor = juce::jmin (maxLag, LAT + (q / sb - (double) si) * sb * spb); }      // repeats the note slice it is in at that moment
                else if (si != lastSt)
                {
                    lastSt = si; const double seg = sb * spb * mag; if (anchor >= LAT + juce::jmax (sb * spb, seg) - 2 || anchor > maxLag * 0.9) hold = true;      // the slice is complete: recording stops, the repeat stays the same for ever
                    jump (juce::jlimit ((double) LAT, maxLag, rv ? anchor - seg : anchor), rate);
                }
            }
            else if (wasStut) { wasStut = false; if (hold) { hold = false; fresh = 0; } jump (LAT, rate); lastWin = wi; }
            else if (env >= 1 && (wi != lastWin || (wasRev && ! rv)))
            {
                double to = LAT; if (! rv && mag > 1) to += (mag - 1.0) * ((double) (wi + 1) * wb - q) * spb; jump (juce::jmin (to, LAT + fresh, maxLag), rate); lastWin = wi;
            }
            wasRev = rv; lagA = juce::jlimit ((double) LAT, maxLag, lagA); lagB = juce::jlimit ((double) LAT, maxLag, lagB);

            float a, b; read (lagA, mag, a, b); if (xf < 1) { float x, y; read (lagB, std::abs (rateB), x, y); const float w = xf * xf * (3 - 2 * xf); a = x + (a - x) * w; b = y + (b - y) * w; xf += fade; }
            const float g = juce::jmin (1.0f, env * 8), w = wet.next(); l[i] = dsp::mix (dl[i], a * g, w); r[i] = dsp::mix (dr[i], b * g, w);
        }
    }
};
} // namespace

Module* makeTimeTape() { return new TimeTape(); }
