// 2.7: every effect with a new engine is measured against the engine of 2.6 in the same rack ("v27" off), plus the repairs of the older code
#include "Bench.h"
#include "HostedModule.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }
String db1 (double v) { return String (v, 1) + " dB"; }
struct Pair { One o; Pair (const char* type, bool isNew) : o (type) { o.set ("v27", isNew ? 1.0f : 0.0f); o.sync(); } };
Sig cut (const Sig& s, int from, int n) { Sig y (n); std::copy_n (s.l.data() + from, n, y.l.data()); std::copy_n (s.r.data() + from, n, y.r.data()); return y; }
Sig noise (int n, float a, int seed = 3) { Sig s (n); Random r (seed); for (int i = 0; i < n; ++i) { s.l[(size_t) i] = a * (2 * r.nextFloat() - 1); s.r[(size_t) i] = a * (2 * r.nextFloat() - 1); } return s; }

std::vector<float> spectrum (const Sig& s, int from, int order) { juce::dsp::FFT fft (order); const int n = 1 << order; std::vector<float> b ((size_t) (2 * n), 0.0f); std::copy_n (s.l.data() + from, n, b.data()); fft.performFrequencyOnlyForwardTransform (b.data(), true); b.resize ((size_t) n / 2); return b; }

// A sine whose period fits the window exactly: every harmonic lands on a multiple of k, everything else is folded back. Level of the folded part up to 20 kHz against the whole
double aliasing (const Sig& y, int from, int order, int k)
{
    const auto s = spectrum (y, from, order); const int n = 1 << order, top = (int) (20000.0 / 48000 * n), low = n / 1000; double bad = 0, all = 0;
    for (int i = low; i < top; ++i) { const double e = (double) s[(size_t) i] * s[(size_t) i]; all += e; if (i % k != 0) bad += e; } return 10 * std::log10 (bad / all + 1.0e-20);
}
Sig exactSine (int n, int order, int k, float a) { Sig s (n); for (int i = 0; i < n; ++i) s.l[(size_t) i] = s.r[(size_t) i] = a * (float) std::sin (tau * (double) (((int64) i * k) % (1 << order)) / (1 << order)); return s; }

// The wave between the samples: 16x with a long windowed sinc, independent of the limiter's own detector
float truePeak (const Sig& s, int from)
{
    static const auto table = [] { std::vector<std::array<double, 128>> t (16); for (int p = 0; p < 16; ++p) for (int j = 0; j < 128; ++j) { const double d = j - 63 - p / 16.0, w = 0.5 + 0.5 * std::cos (MathConstants<double>::pi * d / 64.5); t[(size_t) p][(size_t) j] = (std::abs (d) < 1.0e-9 ? 1.0 : std::sin (MathConstants<double>::pi * d) / (MathConstants<double>::pi * d)) * w; } return t; }();
    double top = 0; for (int i = from; i + 128 < s.size(); ++i) { if (jmax (std::abs (s.l[(size_t) i + 63]), std::abs (s.l[(size_t) i + 64])) < 0.5 * top) continue; for (auto& t : table) { double a = 0; for (int j = 0; j < 128; ++j) a += t[(size_t) j] * s.l[(size_t) (i + j)]; top = jmax (top, std::abs (a)); } } return (float) top;
}
// An effect alone, without the rack around it: neither the DC filter nor the guards of the rack can hide a mistake
struct Bare
{
    Module::Ptr m; double sr; Bare (const char* type, double rate) : m (createInternalModule (type)), sr (rate) { m->prepare (sr, 512); }
    void set (const char* id, float v) { auto* p = m->find (id); p->setValue (v); p->eff = p->base; }
    Sig go (Sig s) { ChunkInfo ci; ci.sampleRate = sr; for (int i = 0; i + kChunk <= s.size(); i += kChunk) m->process (s.l.data() + i, s.r.data() + i, kChunk, ci); return s; }
};
double bestTime (const std::function<double()>& f, int times = 5) { double b = 1.0e9; for (int i = 0; i < times; ++i) b = jmin (b, f()); return b; }
}

//============================================================================== DRIVE
void drive27()
{
    allocs = 0; const char* names[] { "Tube", "Soft", "Hard", "Fold", "Sine", "Rectify", "Fuzz", "Tape", "Crush", "Triode", "Transformer", "Diode" }; constexpr int order = 16, skip = 9600, n = skip + (1 << order);
    for (int k : { 4097, 9557 })
    {
        const auto in = exactSine (n, order, k, 0.5f); String row; double sum = 0; int count = 0; for (int t = 0; t < 12; ++t)
        {
            if (t == 8) continue; double r[2] {}; for (int e = t > 8 ? 1 : 0; e < 2; ++e) { Pair p ("dist", e == 1); p.o.set (t > 8 ? "type2" : "type", (float) (t > 8 ? t - 8 : t)); p.o.set ("drive", 30); p.o.set ("out", -9); r[e] = aliasing (p.o.go (in), skip, order, k); }
            if (t < 8) { row << names[t] << " " << db1 (r[0]) << " > " << db1 (r[1]) << "   "; sum += r[0] - r[1]; ++count; check (r[1] < r[0] - 6, String (names[t]) + " " + String (k) + ": less aliasing " + db1 (r[0]) + " > " + db1 (r[1])); } else { row << names[t] << " " << db1 (r[1]) << "   "; check (r[1] < -35, String (names[t]) + ": clean " + db1 (r[1])); }
        }
        say ("aliasing, " + String (k * 48000.0 / 65536, 0) + " Hz, +30 dB, Auto 2x: " + row); say ("    better by " + db1 (sum / count) + " on average");
    }
    // The antiderivative must not cost treble: a quiet sound passes flat
    for (int os : { 1, 2 }) { Pair p ("dist", true); p.o.set ("type", 1); p.o.set ("drive", 0); p.o.set ("out", 0); p.o.set ("os", (float) os); const auto y = p.o.go (impulse (9600, 4800, 0.01f, 0.01f)); std::vector<float> h (y.l.begin() + 4600, y.l.begin() + 5600); const double ref = response (h, 1000, 48000, 0.01), a = dB (response (h, 10000, 48000, 0.01) / ref), b = dB (response (h, 18000, 48000, 0.01) / ref); say ("quiet sound at " + String (1 << os) + "x: 10 kHz " + db1 (a) + ", 18 kHz " + db1 (b)); check (std::abs (a) < 0.5 && std::abs (b) < 1.5, "Drive keeps the treble"); }
    // Low sample rates: the pole that gives the treble back has to stay below half the sample rate
    for (double rate : { 8000.0, 11025.0, 16000.0, 22050.0, 32000.0, 44100.0 })
    {
        bool ok = true; float low = 9; for (int os = 0; os < 3; ++os) for (int t = 0; t < 12; ++t) { Bare b ("dist", rate); b.set (t > 8 ? "type2" : "type", (float) (t > 8 ? t - 8 : t)); b.set ("os", (float) os); b.set ("stg", (float) (t % 3)); const auto y = b.go (noise (9600, 0.5f)); ok = ok && finite (y) && peak (y) < 4; low = jmin (low, rms (y, 4800, 9600)); }
        Bare b ("dist", rate); b.set ("type", 1); b.set ("drive", 0); b.set ("out", 0); b.set ("os", 0); const auto y = b.go (impulse (9600, 4800, 0.01f, 0.01f)); const std::vector<float> h (y.l.begin() + 4600, y.l.begin() + 5600); const double top = jmin (18000.0, 0.4 * rate), g = dB (response (h, top, rate, 0.01) / response (h, rate / 48, rate, 0.01));
        say ("Drive at " + String (rate, 0) + " Hz, every type at 1x, 2x and 4x: quietest " + db1 (dB (low)) + ", 1x at " + String (top, 0) + " Hz " + db1 (g)); check (ok && low > 0.01f, "Drive works at " + String (rate, 0) + " Hz"); check (g > -6 && g < 1.5, "Drive keeps the treble at " + String (rate, 0) + " Hz");
    }
    // Coming back to a type must not play what its filters held the last time
    for (int t : { 7, 10 })
    {
        Bare b ("dist", 48000); auto pick = [&] (int x) { b.set ("type", (float) jmin (x, 8)); b.set ("type2", (float) jmax (0, x - 8)); }; b.set ("os", 0); pick (t); Sig dc (4800); for (auto& x : dc.l) x = 0.8f; dc.r = dc.l; b.go (dc); pick (1); b.go (Sig (96000)); pick (t);
        const float left = peak (b.go (Sig (4800))); say (String (names[t]) + " again after a second of silence: " + db1 (dB (left))); check (left < 1.0e-5f, String (names[t]) + " starts empty");
    }
    // Slope of Tube at zero: quiet sound must have almost no harmonics left
    double h2[2]; for (int e = 0; e < 2; ++e) { Pair p ("dist", e == 1); p.o.set ("drive", 0); const auto y = p.o.go (sine (500, 48000, 0.02f)); h2[e] = dB (mag (y, 1000, 9600) / mag (y, 500, 9600)); } say ("Tube, 2nd harmonic of a sine at -34 dB: " + db1 (h2[0]) + " > " + db1 (h2[1])); check (h2[1] < h2[0] - 6, "Tube has no kink at zero");
    // Characters of the new types
    { Pair p ("dist", true); p.o.set ("type2", 1); p.o.set ("drive", 0); const auto y = p.o.go (sine (500, 48000, 0.25f)); const double a = mag (y, 500, 9600), two = dB (mag (y, 1000, 9600) / a), three = dB (mag (y, 1500, 9600) / a); say ("Triode: 2nd harmonic " + db1 (two) + ", 3rd " + db1 (three)); check (two > -30 && three < two - 12, "Triode makes a clean 2nd harmonic"); }
    { double th[2]; int i = 0; for (double hz : { 50.0, 2000.0 }) { Pair p ("dist", true); p.o.set ("type2", 2); p.o.set ("drive", 6); const auto y = p.o.go (sine (hz, 96000, 0.25f)); th[i++] = dB (mag (y, 3 * hz, 9600) / mag (y, hz, 9600)); } say ("Transformer: 3rd harmonic at 50 Hz " + db1 (th[0]) + ", at 2 kHz " + db1 (th[1])); check (th[0] > th[1] + 6, "Transformer saturates the lows first"); }
    { Pair p ("dist", true); p.o.set ("type2", 3); p.o.set ("drive", 12); const auto y = p.o.go (sine (500, 48000, 0.25f)); const double a = mag (y, 500, 9600); say ("Diode: 2nd " + db1 (dB (mag (y, 1000, 9600) / a)) + ", 3rd " + db1 (dB (mag (y, 1500, 9600) / a))); check (mag (y, 1000, 9600) > 0.02 * a, "Diode is asymmetric"); }
    { String row; double ref = 0; for (int t = 0; t < 12; ++t) { if (t == 8) continue; Pair p ("dist", true); if (t > 8) p.o.set ("type2", (float) (t - 8)); else p.o.set ("type", (float) t); const auto y = p.o.go (testSignal (48000)); const double e = dB (rms (y, 9600, 48000)); if (t == 1) ref = e; row << names[t] << " " << db1 (e) << "  "; check (finite (y) && peak (y) < 2.0f, String (names[t]) + ": in range"); if (t > 8) check (std::abs (e - ref) < 6, String (names[t]) + ": level close to the others"); } say ("level at the default setting: " + row); }
    // Type changes while playing, all types and stages
    { Pair p ("dist", true); bool ok = true; const auto in = testSignal (4800); for (int i = 0; i < 60; ++i) { p.o.set ("type", (float) (i * 5 % 9)); p.o.set ("type2", (float) (i % 5 > 2 ? i % 4 : 0)); p.o.set ("stg", (float) (i % 3)); p.o.set ("bias", (float) ((i % 7) - 3) / 3.0f); p.o.set ("drive", (float) (i * 11 % 49)); const auto y = p.o.go (in); ok = ok && finite (y) && peak (y) < 4.1f; } check (ok, "Drive: every change stays in range"); }
    { double t[2]; const auto in = testSignal (96000); for (int e = 0; e < 2; ++e) { Pair p ("dist", e == 1); p.o.set ("type", 1); t[e] = bestTime ([&] { double s = 0; run (*p.o.p, in, { 256 }, false, &s); return s; }) / 2 * 100; } say ("CPU of one Drive (Soft, 2x): " + String (t[0], 2) + " % > " + String (t[1], 2) + " % of a core"); timing (t[1] < 2.0, "Drive stays light"); }
    check (allocs == 0, "no allocation on the audio thread");
}

//============================================================================== LIMITER
void limit27()
{
    allocs = 0; const float ceil = -1; struct Case { const char* name; Sig s; }; std::vector<Case> cases;
    { Sig s (48000); for (int i = 0; i < s.size(); ++i) s.l[(size_t) i] = s.r[(size_t) i] = 1.4125f * (float) std::sin (tau * 0.25 * i + tau / 8); cases.push_back ({ "sine at 12 kHz between the samples, +3 dBTP", s }); }
    { Sig s (48000); for (int i = 0; i < s.size(); ++i) s.l[(size_t) i] = s.r[(size_t) i] = (float) (1.4125 * std::sin (tau * 11025.0 / 48000 * i + 0.4) * (0.6 + 0.4 * std::sin (tau * 3 * i / 48000))); cases.push_back ({ "11 kHz with a moving level", s }); }
    cases.push_back ({ "white noise +6 dB", noise (48000, 2.0f) }); { auto s = testSignal (48000); for (auto* c : { &s.l, &s.r }) for (auto& x : *c) x *= 4; cases.push_back ({ "drums and saw, 12 dB over", s }); }
    cases.push_back ({ "white noise +18 dB", noise (48000, 8.0f, 7) }); { auto s = testSignal (48000); for (auto* c : { &s.l, &s.r }) for (auto& x : *c) x *= 12; cases.push_back ({ "drums and saw, 22 dB over", s }); }
    { Sig s (48000); for (int i = 0; i < s.size(); ++i) s.l[(size_t) i] = s.r[(size_t) i] = ((i / 97) & 1) ? 1.2f : -1.2f; cases.push_back ({ "square wave", s }); }
    for (auto& c : cases)
    {
        double tp[3], sp[3]; for (int e = 0; e < 3; ++e) { Pair p ("limit", e > 0); p.o.set ("ceil", ceil); p.o.set ("tp", e == 2 ? 1.0f : 0.0f); const auto y = p.o.go (c.s); tp[e] = dB (truePeak (y, 4800)); sp[e] = dB (peak (y, 4800)); check (finite (y), "clean"); }
        say (String (c.name).paddedRight (' ', 46) + "true peak over the ceiling: 2.6 " + db1 (tp[0] - ceil) + "   sample peak mode " + db1 (tp[1] - ceil) + "   True Peak " + String (tp[2] - ceil, 2) + " dB");
        check (tp[2] <= ceil + 0.01, String (c.name) + ": true peak stays under the ceiling " + String (tp[2] - ceil, 3)); check (sp[1] <= ceil + 0.001 && sp[2] <= ceil + 0.001, String (c.name) + ": samples stay under the ceiling"); check (tp[2] > ceil - 3.5, String (c.name) + ": not pushed down needlessly " + String (tp[2] - ceil, 2));
    }
    // Below the ceiling nothing changes but the time
    { Pair p ("limit", true); const auto in = sine (1000, 48000, 0.4f); const auto y = p.o.go (in); const float d = diff (in, y, 9600, p.o.lat()); say ("latency " + String (p.o.lat()) + " samples (" + String (p.o.lat() / 48.0, 2) + " ms), quiet sound differs by " + String (d, 5)); check (p.o.lat() > 0 && p.o.lat() <= 96, "less than 2 ms"); check (d < 0.004f, "quiet sound passes (only the 5 Hz filter)");
      p.o.p->rack.setLive (true); pump (150); p.o.sync(); check (p.o.lat() <= 96 && ! p.o.m->liveNow(), "Live plays the same limiter"); }
    // Release: a lone peak recovers fast, long reduction slowly
    { double back[2]; for (int dense = 0; dense < 2; ++dense) { Pair p ("limit", true); p.o.set ("rel", 50); Sig s = sine (400, 72000, 0.3f); const int from = dense ? 4800 : 23520; for (int i = from; i < 24000; ++i) { s.l[(size_t) i] *= 12; s.r[(size_t) i] *= 12; } const auto y = p.o.go (s); back[dense] = dB (rms (y, 24000 + 2400, 24000 + 4800) / 0.2121); } say ("50 to 100 ms after a 10 ms peak " + db1 (back[0]) + ", after 0.4 s of reduction " + db1 (back[1])); check (back[0] > -2.0 && back[1] < back[0] - 1.0, "two-stage release"); }
    { double t[3]; auto in = testSignal (192000); for (auto* c : { &in.l, &in.r }) for (auto& x : *c) x *= 4; for (int e = 0; e < 3; ++e) { Pair p ("limit", e > 0); p.o.set ("tp", e == 2 ? 1.0f : 0.0f); t[e] = bestTime ([&] { double s = 0; run (*p.o.p, in, { 256 }, false, &s); return s; }) / 4 * 100; } say ("CPU while limiting: 2.6 " + String (t[0], 3) + " %   sample peak " + String (t[1], 3) + " %   True Peak " + String (t[2], 3) + " % of a core"); timing (t[1] < t[0], "sample peak mode costs less than the engine of 2.6"); timing (t[2] < t[0] * 1.05, "True Peak costs no more than the engine of 2.6"); }
    check (allocs == 0, "no allocation on the audio thread");
}

//============================================================================== REVERB
void reverb27()
{
    allocs = 0;
    // A steady tone into a long tail: how alike is the level to itself some seconds later. One shared LFO makes the tail repeat every 2.2 s
    { double same[2]; for (int e = 0; e < 2; ++e) { Pair p ("reverb", e == 1); p.o.set ("mix", 1); p.o.set ("mod", 1); p.o.set ("decay", 6000); const auto y = p.o.go (sine (1000, 48000 * 44, 0.25f)); std::vector<double> v; for (int i = 48000 * 12; i + 960 <= y.size(); i += 960) v.push_back (rms (y, i, i + 960)); double m = 0; for (double x : v) m += x; m /= (double) v.size(); for (auto& x : v) x -= m; double best = 0; for (int lag = 50; lag < 800; ++lag) { double a = 0, b = 0, c = 0; for (size_t i = 0; i + (size_t) lag < v.size(); ++i) { a += v[i] * v[i + (size_t) lag]; b += v[i] * v[i]; c += v[i + (size_t) lag] * v[i + (size_t) lag]; } best = jmax (best, a / std::sqrt (b * c)); } same[e] = best; } say ("how strongly the tail repeats itself (1 = exactly): " + String (same[0], 2) + " > " + String (same[1], 2)); check (same[0] > 0.95 && same[1] < 0.75, "no periodic chorus in the tail"); }
    // How deep the level of a held chord swings (standard deviation over 0.25 s windows)
    { String row; for (float mod : { 0.3f, 1.0f }) for (int e = 0; e < 2; ++e) { double sum = 0; for (double hz : { 196.0, 440.0, 1000.0, 2093.0 }) { Pair p ("reverb", e == 1); p.o.set ("mix", 1); p.o.set ("mod", mod); auto in = sine (hz, 48000 * 24, 0.1f); for (double k : { 1.26, 1.5 }) { const auto s = sine (hz * k, in.size(), 0.1f); for (int i = 0; i < in.size(); ++i) { in.l[(size_t) i] += s.l[(size_t) i]; in.r[(size_t) i] += s.r[(size_t) i]; } } const auto y = p.o.go (in); double m = 0, q = 0; int n = 0; for (int i = 48000 * 4; i + 12000 <= y.size(); i += 12000) { const double v = dB (rms (y, i, i + 12000)); m += v; q += v * v; ++n; } m /= n; sum += std::sqrt (jmax (0.0, q / n - m * m)) / 4; } row << (e ? " > " : "   Mod " + String (mod, 1) + ": ") << String (sum, 2); } say ("Reverb, held chords, swing of the level in dB (2.6 > 2.7)" + row); }
    // Freeze on and off: step in the wave and in the brightness
    {
        double jump[2], hf[2]; for (int e = 0; e < 2; ++e) { Pair p ("reverb", e == 1); p.o.set ("mix", 1); p.o.set ("damp", 2000); p.o.set ("decay", 8000); p.o.set ("mod", 1); p.o.go (sine (300, 96000, 0.3f)); const float base = kink (p.o.go (sine (300, 48000, 0.3f)), 0, 48000); p.o.set ("frz", 1); const float on = kink (p.o.go (sine (300, 48000, 0.3f)), 0, 48000); p.o.set ("frz", 0); const float off = kink (p.o.go (sine (300, 48000, 0.3f)), 0, 48000); jump[e] = jmax (on, off) / base;
            // Brightness: energy of the difference signal in 5 ms windows, averaged over 24 different noises so that only the switch itself is left
            std::vector<double> w (40, 0.0); for (int k = 0; k < 24; ++k) { Pair q ("reverb", e == 1); q.o.set ("mix", 1); q.o.set ("damp", 2000); q.o.set ("decay", 3000); { const auto y = q.o.go (noise (28800, 0.3f, 10 + k)); for (int i = 28800 - 240; i < 28800; ++i) w[0] += square ((double) y.l[(size_t) i] - y.l[(size_t) i - 1]); } q.o.set ("frz", 1); const auto y = q.o.go (noise (9600, 0.3f, 90 + k)); for (int i = 1; i < 9600; ++i) if (i / 240 + 1 < 40) w[(size_t) (i / 240 + 1)] += square ((double) y.l[(size_t) i] - y.l[(size_t) i - 1]); }
            double most = 0; for (size_t i = 1; i < w.size(); ++i) most = jmax (most, std::abs (10 * std::log10 (w[i] / w[i - 1]))); hf[e] = most; }
        say ("Freeze on / off, sharpest kink against the sound itself: " + String (jump[0], 1) + "x > " + String (jump[1], 1) + "x; largest treble step within 5 ms: " + db1 (hf[0]) + " > " + db1 (hf[1])); check (jump[1] < 1.6, "Freeze switches without a click " + String (jump[1], 2)); check (hf[1] < 1.5, "Freeze does not jump in brightness " + db1 (hf[1]));
    }
    for (int m = 0; m < 4; ++m) { Pair p ("reverb", true); p.o.set ("mode", (float) m); p.o.set ("mix", 1); p.o.go (noise (96000, 0.3f)); p.o.set ("frz", 1); const Sig none (48000); p.o.go (none); const auto a = p.o.go (none); for (int i = 0; i < 18; ++i) p.o.go (none); const auto b = p.o.go (none); const double d = dB (rms (b, 0, 48000) / rms (a, 0, 48000)); check (std::abs (d) < 1.0, "Freeze holds, mode " + String (m) + " " + db1 (d)); }
    // The four characters
    { const char* names[] { "Hall", "Plate", "Room", "Shimmer" }; String row; for (int m = 0; m < 4; ++m) { Pair p ("reverb", true); p.o.set ("mode", (float) m); p.o.set ("mix", 1); p.o.set ("mod", 0); const auto y = p.o.go (impulse (144000, 4800, 1, 1)); auto e = [&] (double from, double to) { double s = 0; for (int i = 4800 + (int) (from * 48); i < 4800 + (int) (to * 48); ++i) s += (double) y.l[(size_t) i] * y.l[(size_t) i]; return s; }; const double all = e (0, 2900); double acc = 0; int t60 = 0; for (int ms = 2900; ms > 0 && t60 == 0; ms -= 10) { acc += e (ms - 10, ms); if (acc > all * 1.0e-6) t60 = ms; } row << names[m] << ": first 80 ms " << db1 (10 * std::log10 (e (0, 80) / all)) << ", tail level " << db1 (10 * std::log10 (all)) << ", -60 dB after " << t60 << " ms   "; check (finite (y) && p.o.lat() == 0, "no latency"); } say (row); }
    { Pair p ("reverb", true); p.o.set ("mode", 3); p.o.set ("mix", 1); p.o.set ("decay", 6000); p.o.set ("mod", 0); auto in = sine (440, 144000, 0.3f); for (int i = 48000; i < 144000; ++i) in.l[(size_t) i] = in.r[(size_t) i] = 0; const auto y = p.o.go (in); auto near1 = [&] (double hz, int from) { const auto part = cut (y, from, 24000); double e = 0; for (int i = -40; i <= 40; i += 2) e += square ((double) mag (part, hz + i, 0)); return std::sqrt (e); }; const double a = near1 (440, 60000), around = near1 (880, 60000), c = near1 (1760, 60000), a2 = near1 (440, 108000), b2 = near1 (880, 108000); say ("Shimmer, octave against the tone: 0.25 s after it ends " + db1 (dB (around / a)) + ", 1.25 s after " + db1 (dB (b2 / a2))); say ("Shimmer tail: octave above " + db1 (dB (around / a)) + ", two octaves " + db1 (dB (c / a))); check (around > 0.05 * a, "an octave rises from the tail"); }
    // Nothing blows up: 30 s decay, everything moves, modes switch
    { bool ok = true; float top = 0; Pair p ("reverb", true); p.o.set ("decay", 30000); p.o.set ("mix", 1); p.o.set ("damp", 20000); p.o.set ("lc", 20); const auto in = testSignal (4800); for (int i = 0; i < 300; ++i) { p.o.set ("mode", (float) (i / 7 % 4)); p.o.set ("size", (float) (i % 11) / 10.0f); p.o.set ("frz", i % 13 > 9 ? 1.0f : 0.0f); const auto y = p.o.go (in); ok = ok && finite (y); top = jmax (top, peak (y)); } check (ok && top < 4.1f, "everything moving stays in range " + String (top, 2)); Pair q ("reverb", true); q.o.set ("mode", 3); q.o.set ("decay", 30000); q.o.set ("mix", 1); q.o.set ("damp", 20000); q.o.set ("lc", 20); q.o.go (noise (96000, 0.5f)); const Sig none (48000); const float a = rms (q.o.go (none), 0, 48000); for (int i = 0; i < 40; ++i) q.o.go (none); const float b = rms (q.o.go (none), 0, 48000); say ("Shimmer, 30 s decay, 40 s of silence: " + db1 (dB (b / a))); check (b < a * 0.1f, "Shimmer dies away"); }
    { double t[2]; const auto in = testSignal (96000); for (int e = 0; e < 2; ++e) { Pair p ("reverb", e == 1); t[e] = bestTime ([&] { double s = 0; run (*p.o.p, in, { 256 }, false, &s); return s; }) / 2 * 100; } say ("CPU: " + String (t[0], 2) + " % > " + String (t[1], 2) + " % of a core"); timing (t[1] < 3, "Reverb stays light"); }
    check (allocs == 0, "no allocation on the audio thread");
}

//============================================================================== FORMANT, LADDER
void filter27()
{
    allocs = 0;
    static const float F[5][4] { { 730, 1090, 2440, 3400 }, { 530, 1840, 2480, 3500 }, { 270, 2290, 3010, 3700 }, { 570, 840, 2410, 3300 }, { 300, 870, 2240, 3200 } }; const char* vowels = "AEIOU";
    for (int w = 0; w < 5; ++w)
    {
        String row; row << "Formant " << String::charToString ((juce_wchar) vowels[w]) << ":"; double hole[2] {}, tops[2][4]; for (int e = 0; e < 2; ++e)
        {
            Pair p ("formant", e == 1); p.o.set ("vowel", (float) w / 4); const auto y = p.o.go (impulse (28800, 4800, 1, 1)); const std::vector<float> h (y.l.begin() + 4790, y.l.end()); auto at = [&] (double hz) { return dB (response (h, hz, 48000, 1)); }; for (int k = 0; k < 4; ++k) tops[e][k] = at (F[w][k]);
            row << (e ? "   2.7" : "   2.6"); double deepest = 1000; for (int k = 0; k < 3; ++k) { double low = 1000; for (int i = 1; i < 60; ++i) low = jmin (low, (double) at (F[w][k] * std::pow (F[w][k + 1] / F[w][k], i / 60.0))); const double depth = jmin (tops[e][k], tops[e][k + 1]) - low; row << " " << db1 (depth); deepest = jmin (deepest, low); } hole[e] = deepest - tops[e][0];
        }
        say (row + "   (valley under the lower of its two peaks)"); check (tops[1][0] > tops[1][1] - 3 && std::abs (tops[1][0] - tops[0][0]) < 3, "first formant keeps its level");
    }
    { Pair p ("ladder", true); p.o.set ("res", 1); p.o.set ("cut", 1000); auto in = impulse (144000, 100, 0.8f, 0.8f); const auto y = p.o.go (in); const auto s = spectrum (y, 144000 - 65536, 16); int k = 10; for (int i = 10; i < (int) s.size(); ++i) if (s[(size_t) i] > s[(size_t) k]) k = i; const double hz = k * 48000.0 / 65536, level = rms (y, 96000, 144000); say ("Ladder at Reso 100 %: sings at " + String (hz, 0) + " Hz (Cutoff 1000), level " + db1 (dB (level)) + ", 3rd harmonic " + db1 (dB (mag (y, 3 * hz, 96000) / mag (y, hz, 96000)))); check (level > 0.02 && std::abs (hz / 1000 - 1) < 0.06, "clean self-oscillation at the cutoff"); check (dB (mag (y, 3 * hz, 96000) / mag (y, hz, 96000)) < -25, "close to a sine"); }
    { bool ok = true; float top = 0; for (int t = 0; t < 4; ++t) for (float hz : { 20.0f, 300.0f, 5000.0f, 20000.0f }) for (float d : { 0.0f, 36.0f }) { Pair p ("ladder", true); p.o.set ("type", (float) t); p.o.set ("cut", hz); p.o.set ("res", 1); p.o.set ("drive", d); const auto y = p.o.go (noise (24000, 1.0f)); ok = ok && finite (y); top = jmax (top, peak (y)); } say ("Ladder extremes, highest peak " + String (top, 2)); check (ok && top < 4.1f, "stable everywhere"); }
    // HP under high Drive: all four stages saturate, and what they hold back has to cancel all the same
    for (float drive : { 0.0f, 24.0f, 36.0f }) for (float res : { 0.0f, 0.6f })
    {
        Bare b ("ladder", 48000); b.set ("type", 3); b.set ("cut", 1000); b.set ("res", res); b.set ("drive", drive); Sig dc (24000); for (auto& x : dc.l) x = 0.5f; dc.r = dc.l; const auto y = b.go (dc); const double rest = dB (rms (y, 19200, 24000) / 0.5);
        Bare c ("ladder", 48000); c.set ("type", 3); c.set ("cut", 1000); c.set ("res", res); c.set ("drive", drive); const auto z = c.go (sine (20, 96000, 0.5f)); const double deep = dB (mag (z, 20, 48000) / 0.5);
        say ("Ladder HP 1 kHz, Drive " + String (drive, 0) + " dB, Reso " + String (res * 100, 0) + " %: DC " + db1 (rest) + ", 20 Hz " + db1 (deep)); check (rest < -80, "HP stops DC"); check (deep < -40, "HP stops 20 Hz");
    }
    { String row; for (int e = 0; e < 2; ++e) { Pair p ("ladder", e == 1); p.o.set ("res", 0.0f); p.o.set ("drive", 0); p.o.set ("cut", 1000); const auto y = p.o.go (impulse (9600, 4800, 0.01f, 0.01f)); const std::vector<float> h (y.l.begin() + 4780, y.l.end()); row << (e ? "   2.7: " : "2.6: ") << db1 (dB (response (h, 100, 48000, 0.01))) << " at 100 Hz, " << db1 (dB (response (h, 4000, 48000, 0.01))) << " at 4 kHz"; if (e) check (std::abs (dB (response (h, 100, 48000, 0.01))) < 0.5 && dB (response (h, 4000, 48000, 0.01)) < -44, "24 dB per octave"); } say ("Ladder, quiet: " + row); double h3[2]; for (int e = 0; e < 2; ++e) { Pair p ("ladder", e == 1); p.o.set ("res", 0.6f); p.o.set ("drive", 12); p.o.set ("cut", 800); const auto y = p.o.go (sine (400, 48000, 0.4f)); h3[e] = dB (mag (y, 1200, 9600) / mag (y, 400, 9600)); } say ("3rd harmonic below the cutoff at Reso 60 %, Drive 12 dB: " + db1 (h3[0]) + " > " + db1 (h3[1])); }
    { double t[2]; const auto in = testSignal (96000); for (int e = 0; e < 2; ++e) { Pair p ("ladder", e == 1); t[e] = bestTime ([&] { double s = 0; run (*p.o.p, in, { 256 }, false, &s); return s; }) / 2 * 100; } say ("Ladder CPU: " + String (t[0], 2) + " % > " + String (t[1], 2) + " % of a core"); timing (t[1] < 2, "Ladder stays light"); }
    check (allocs == 0, "no allocation on the audio thread");
}

// The new engines must be about as loud as the ones they replace: factory patches and habits stay valid
void level27()
{
    const auto drums = testSignal (144000), hiss = noise (144000, 0.25f); auto loud = [] (Pair& p, const Sig& in) { const auto y = p.o.go (in); return (double) dB (rms (y, 48000, 144000)); };
    auto both = [&] (const String& name, const char* type, std::initializer_list<std::pair<const char*, float>> set, double most) { double d[2][2]; for (int e = 0; e < 2; ++e) { Pair p (type, e == 1); for (auto& s : set) p.o.set (s.first, s.second); d[e][0] = loud (p, drums); d[e][1] = loud (p, hiss); } const double a = d[1][0] - d[0][0], b = d[1][1] - d[0][1]; say (name.paddedRight (' ', 26) + "drums " + db1 (d[0][0]) + " > " + db1 (d[1][0]) + "   noise " + db1 (d[0][1]) + " > " + db1 (d[1][1])); check (std::abs (a) < most && std::abs (b) < most, name + ": as loud as before " + db1 (a) + " / " + db1 (b)); };
    const char* names[] { "Tube", "Soft", "Hard", "Fold", "Sine", "Rectify", "Fuzz", "Tape", "Crush" }; for (int t = 0; t < 9; ++t) both ("Drive " + String (names[t]), "dist", { { "type", (float) t } }, 1.5);
    both ("Limiter +6 dB", "limit", { { "gain", 6 } }, 1.5); both ("Reverb", "reverb", { { "mix", 1 } }, 1.5); both ("Reverb, 8 s", "reverb", { { "mix", 1 }, { "decay", 8000 }, { "size", 1 } }, 2); both ("Delay", "delay", {}, 0.5); both ("Formant A", "formant", { { "vowel", 0 } }, 2); both ("Formant I", "formant", { { "vowel", 0.5f } }, 2);
    both ("Ladder", "ladder", {}, 1.5); both ("Ladder, Reso 80 %", "ladder", { { "res", 0.8f }, { "cut", 800 } }, 2.5); both ("Chorus", "chorus", {}, 1.5); both ("Flanger", "flanger", {}, 0.5); both ("Phaser", "phaser", {}, 0.5); both ("Transient", "trans", {}, 1.5);
}

//============================================================================== DELAY, STUTTER, REVERSER, TAPE STOP, CHORUS, FLANGER, PHASER, TRANSIENT
void motion27()
{
    allocs = 0;
    { double late[2]; for (int e = 0; e < 2; ++e) { Pair p ("delay", e == 1); p.o.set ("sync", 0); p.o.set ("time", 100); p.o.set ("fb", 0); p.o.set ("mix", 1); p.o.set ("mod", 1); p.o.set ("lc", 20); p.o.set ("hc", 20000); Sig in (48000 * 20); int count = 0; for (int i = 12000; i < in.size() - 12000; i += 12000) in.l[(size_t) i] = in.r[(size_t) i] = 0.5f; const auto y = p.o.go (in); double sum = 0; for (int i = 12000; i < in.size() - 12000; i += 12000) { int k = i + 3600; for (int j = i + 3600; j < i + 7200; ++j) if (std::abs (y.l[(size_t) j]) > std::abs (y.l[(size_t) k])) k = j; sum += (k - i) / 48.0; ++count; } late[e] = sum / count; } say ("Delay 100 ms with full Wobble, average echo: " + String (late[0], 2) + " > " + String (late[1], 2) + " ms"); check (std::abs (late[1] - 100) < 0.4 && late[0] > 103, "Wobble no longer shifts the time"); }

    { double folded[2]; for (int e = 0; e < 2; ++e) { Pair p ("stutter", e == 1); p.o.set ("div", 16); p.o.set ("pitch", 7); p.o.go (sine (9000, 9600, 0.5f)); p.o.set ("on", 1); const int len = (int) (0.125 * 48000 * 60 / hostBpm); const auto y = p.o.go (sine (9000, 48000, 0.5f)); const auto part = cut (y, 4 * len + 300, len - 600); double all = 0, bad = 0; for (int hz = 200; hz < 20000; hz += 50) { const double m = mag (part, hz, 0); all += m * m; bad += m * m; } folded[e] = 10 * std::log10 (bad / (rms (sine (9000, 9600, 0.5f), 0, 9600) * 2)); ignoreUnused (all); } say ("Stutter, 9 kHz after four steps of +7 st (well above the audible band), what is left below 20 kHz: " + db1 (folded[0]) + " > " + db1 (folded[1])); check (folded[1] < folded[0] - 20, "nothing folds back"); }

    // Tape Stop: the read position is known, so the ideal output is too
    { double err[2]; for (int e = 0; e < 2; ++e) { Pair p ("tape", e == 1); p.o.set ("down", 1000); p.o.go (Sig (480)); p.o.set ("stop", 1); const double hz = 9000; const int n = 36000; const auto y = p.o.go (sine (hz, n, 0.5f)); float speed = 1; double lag = 0, bad = 0, all = 0; const float dn = 1.0f / 48000.0f; for (int i = 0; i < n; ++i) { speed = jlimit (0.0f, 1.0f, speed - dn); lag += 1.0 - speed; const double x = 0.5 * std::sin (tau * hz * (i - (float) lag) / 48000) * jmin (1.0f, speed * 8); bad += square (y.l[(size_t) i] - x); all += x * x; } err[e] = 10 * std::log10 (bad / all); } say ("Tape Stop, 9 kHz, error against the exact wave: " + db1 (err[0]) + " > " + db1 (err[1])); check (err[1] < err[0] - 8, "Tape Stop keeps the treble"); }
    { double top[2]; const double keep = hostBpm; hostBpm = 60.0 * 48000 * 0.5 / 12000.25; for (int e = 0; e < 2; ++e) { Pair p ("revers", e == 1); p.o.set ("div", 11); p.o.set ("xf", 0.02f); const auto y = p.o.go (sine (12000, 24000 * 2, 0.5f)); top[e] = dB (rms (y, 14000, 22000) / 0.35355); } hostBpm = keep; say ("Reverser, 12 kHz between two samples: " + db1 (top[0]) + " > " + db1 (top[1])); check (top[1] > top[0] + 0.8, "Reverser keeps the treble"); }

    { String row; for (const char* type : { "chorus", "flanger", "phaser" }) { double lv[2]; for (int e = 0; e < 2; ++e) { Pair p (type, e == 1); const auto y = p.o.go (noise (96000, 0.3f)); lv[e] = dB (rms (y, 9600, 96000)); check (finite (y), String (type) + " clean"); } row << type << " " << db1 (lv[0]) << " > " << db1 (lv[1]) << "   "; check (std::abs (lv[0] - lv[1]) < 1.5, String (type) + ": same loudness"); } say ("level: " + row); }
    { double same[2]; for (int e = 0; e < 2; ++e) { Pair p ("chorus", e == 1); p.o.set ("mix", 1); p.o.set ("rate", 1); p.o.set ("depth", 0.6f); const auto y = p.o.go (sine (700, 48000 * 24, 0.25f)); std::vector<double> v; for (int i = 4800; i + 480 <= y.size(); i += 480) v.push_back (rms (y, i, i + 480)); double m = 0; for (double x : v) m += x; m /= (double) v.size(); double best = 0; for (int lag = 60; lag < 600; ++lag) { double a = 0, b = 1.0e-12, c = 1.0e-12; for (size_t i = 0; i + (size_t) lag < v.size(); ++i) { const double x = v[i] - m, z = v[i + (size_t) lag] - m; a += x * z; b += x * x; c += z * z; } best = jmax (best, a / std::sqrt (b * c)); } same[e] = best; } say ("Chorus, how strongly the beating repeats within 6 s: " + String (same[0], 2) + " > " + String (same[1], 2)); check (same[1] < same[0] - 0.1, "the voices do not line up again"); }

    { Pair p ("flanger", true); p.o.set ("tz", 1); p.o.sync(); pump (150); p.o.sync(); const int lat = p.o.lat(); p.o.set ("fb", 0); p.o.set ("st", 0); p.o.set ("rate", 0.1f); p.o.set ("depth", 0.3f); p.o.go (noise (24000, 0.3f)); const auto y = p.o.go (noise (48000 * 11, 0.3f, 9)); double low = 1, all = rms (y, 0, y.size()); for (int i = 0; i + 48 < y.size(); i += 12) low = jmin (low, (double) rms (y, i, i + 48)); say ("Flanger Through-Zero: latency " + String (lat) + " samples, deepest cancellation over 1 ms " + db1 (dB (low / all))); check (lat == 96, "2 ms are reported"); check (dB (low / all) < -30, "both paths meet and cancel"); p.o.set ("mix", 0); p.o.go (Sig (4800)); auto in = testSignal (24000); for (auto* c : { &in.l, &in.r }) for (auto& x : *c) x *= 0.5f; Pair old ("flanger", false); old.o.set ("mix", 0); old.o.go (Sig (4800)); const float off = diff (old.o.go (in), p.o.go (in), 9600, lat); check (off < 2.0e-5f, "dry sound is aligned " + String (off, 7)); p.o.set ("tz", 0); p.o.sync(); pump (150); p.o.sync(); check (p.o.lat() == 0, "off again: no latency"); }

    { double jump[2]; for (int e = 0; e < 2; ++e) { Pair p ("phaser", e == 1); p.o.set ("mix", 1); p.o.set ("fb", 0.8f); const auto in = sine (300, 9600, 0.4f); p.o.go (in); float base = 0, most = 0; for (int i = 0; i < 20; ++i) base = jmax (base, kink (p.o.go (in), 200, 9600)); for (int i = 0; i < 40; ++i) { p.o.set ("stages", (float) (i * 3 % 5)); most = jmax (most, kink (p.o.go (in), 0, 9600)); } jump[e] = most / base; } say ("Phaser, Stages changes, sharpest kink against the sound: " + String (jump[0], 1) + "x > " + String (jump[1], 1) + "x"); check (jump[1] < jmax (2.5, jump[0] * 0.7), "Stages changes without a click"); }

    // Transient: hits with a tail. What Attack does to the tail and what Sustain does to the hit
    {
        const int gap = 24000; Sig in (gap * 6); Random rnd (5); for (int i = 0; i < in.size(); ++i) { const double t = (i % gap) / 48000.0; in.l[(size_t) i] = in.r[(size_t) i] = 0.5f * (float) (std::exp (-t * 9) * std::sin (tau * 180 * t + 1.2) + 0.4 * std::exp (-t * 60) * (2 * rnd.nextFloat() - 1)); }
        auto part = [&] (const Sig& a, const Sig& b, int from, int to) { double x = 0, y = 0; for (int h = 2; h < 6; ++h) for (int i = h * gap + from; i < h * gap + to; ++i) { x += square ((double) a.l[(size_t) i]); y += square ((double) b.l[(size_t) i]); } return 10 * std::log10 (y / x); };
        double r[2][4]; for (int e = 0; e < 2; ++e) for (int k = 0; k < 2; ++k) { Pair p ("trans", e == 1); p.o.set ("att", 0); p.o.set ("sus", 0); const auto dry = p.o.go (in); p.o.set (k ? "sus" : "att", 1); p.o.go (Sig (9600)); const auto y = p.o.go (in); r[e][2 * k] = part (dry, y, 0, 240); r[e][2 * k + 1] = part (dry, y, 7200, 16800); }
        say ("Transient, Attack 100 %: hit " + db1 (r[0][0]) + ", tail " + db1 (r[0][1]) + " > hit " + db1 (r[1][0]) + ", tail " + db1 (r[1][1])); say ("Transient, Sustain 100 %: hit " + db1 (r[0][2]) + ", tail " + db1 (r[0][3]) + " > hit " + db1 (r[1][2]) + ", tail " + db1 (r[1][3]));
        check (r[1][0] > 3 && std::abs (r[1][1]) < 0.3, "Attack leaves the tail alone"); check (r[1][3] > 3 && std::abs (r[1][2]) < 1.0, "Sustain leaves the hit alone");
    }
    { String row; const auto in = testSignal (96000); for (const char* type : { "chorus", "flanger", "phaser", "trans", "delay", "formant" }) { double t[2]; for (int e = 0; e < 2; ++e) { Pair p (type, e == 1); t[e] = bestTime ([&] { double s = 0; run (*p.o.p, in, { 256 }, false, &s); return s; }, 4) / 2 * 100; } row << type << " " << String (t[0], 2) << " > " << String (t[1], 2) << " %   "; timing (t[1] < 1.5, String (type) + " stays light"); } say ("CPU: " + row); }
    check (allocs == 0, "no allocation on the audio thread");
}

//============================================================================== repairs
void fixes27()
{
    allocs = 0;
    {   // Granulator: a long grain played backwards and fast must not leave the line it reads from
        One o ("grain"); auto* g = dynamic_cast<Granulator*> (o.m.get()); o.set ("ssync", 1); o.set ("sdiv", 3); o.set ("rev", 1); o.set ("pitch", 24); o.set ("prnd", 1); o.set ("dens", 20); g->feed = 1 << 30; float reach = 0; bool ok = true; const auto in = noise (24000, 0.3f); for (int i = 0; i < 40; ++i) { ok = ok && finite (o.go (in)); for (int k = 0; k < Granulator::G; ++k) if (g->grainAmp[k] > 0) reach = jmax (reach, (1 - g->grainPos[k]) * Granulator::liveSecs); }
        const float line = (float) nextPowerOfTwo (6 * 48000 + 8) / 48000.0f; say ("Granulator, reverse, +24 st, 1 bar: reads at most " + String (reach, 2) + " s back, the line holds " + String (line, 2) + " s"); check (ok && reach > 4 && reach < line, "grains stay inside the line");
        const auto f = File::createTempFile (".wav"); { auto out = f.createOutputStream(); WavAudioFormat w; std::unique_ptr<AudioFormatWriter> wr (w.createWriterFor (out.release(), 48000, 2, 16, {}, 0)); AudioBuffer<float> b (2, 48000); b.clear(); if (wr) wr->writeFromAudioSampleBuffer (b, 0, 48000); }
        g->loadFile (f); o.set ("mode", 1); o.go (in); g->removeSample(); o.go (in); pump (300); check (g->heldSamples() == 0, "a removed sample leaves the memory"); f.deleteFile();
    }
    {   // Filter: from 12 to 24 dB while something loud is long gone
        double worst = 0; for (int t = 0; t < 5; ++t) { One o ("filter"); o.set ("type", (float) t); o.set ("cut", 400); o.set ("res", 0.1f); o.set ("slope", 1); o.go (sine (90, 9600, 0.9f)); o.set ("slope", 0); const auto quiet = sine (90, 9600, 0.05f); o.go (quiet); const float base = jmax (kink (o.go (quiet), 200, 9600), 1.0e-5f); o.set ("slope", 1); const auto y = o.go (quiet); worst = jmax (worst, (double) peak (y) / 0.05); check (peak (y) < 0.09f, "type " + String (t) + ": no old sound comes out " + String (peak (y), 3)); ignoreUnused (base); } say ("Filter 12 > 24 dB, highest level against the quiet sound: " + String (worst, 2) + "x");
    }
    {   // Poly Pitch wakes from 0 st: the most expensive 64-sample block
        const auto in = testSignal (64); double wake = 0, busy = 0; const double us = 1.0e6, budget = 64 / 48000.0 * us; std::vector<double> all; for (int k = 0; k < 12; ++k) { One o ("pitch"); o.set ("semi", 0); for (int i = 0; i < 400; ++i) o.go (in, 64); o.set ("semi", 5); double top = 0, mean = 0; for (int i = 0; i < 300; ++i) { double s = 0; run (*o.p, in, { 64 }, false, &s); top = i < 120 ? jmax (top, s) : top; mean += s / 300; } all.push_back (top * us); busy += mean * us / 12; } std::sort (all.begin(), all.end()); wake = all[all.size() / 2];
        say ("Poly Pitch, 64-sample block: average " + String (busy, 0) + " us, dearest while waking " + String (wake, 0) + " us of " + String (budget, 0) + " us"); timing (wake < 0.35 * budget, "waking up does not cost a whole block");
    }
    {   // The first block of a render builds the full engines; the host hears about the latency from the message thread only
        auto p = std::make_unique<RafProcessor>(); p->prepareToPlay (48000, 512); p->rack.addInternal (0, -1, "pitch")->find ("semi")->setValue (3); p->rack.setLive (true); const auto in = testSignal (512); run (*p, in, { 512 }); std::atomic<int> here { 0 }, there { 0 }; const auto me = Thread::getCurrentThreadId(); auto old = p->rack.onLatencyChanged; p->rack.onLatencyChanged = [&] (int l) { ++(Thread::getCurrentThreadId() == me ? here : there); old (l); };
        p->rack.setNonRealtime (true); std::thread ([&] { AudioBuffer<float> b (4, 512); b.clear(); MidiBuffer m; p->processBlock (b, m); }).join(); check (there == 0, "the render thread tells the host nothing"); pump (300); check (here > 0 && p->getLatencySamples() == p->rack.getLatency() && p->getLatencySamples() > 0, "the message thread does"); p->rack.onLatencyChanged = old;
    }
    check (allocs == 0, "no allocation on the audio thread");
}

// With an installed VST3: knobs that outlive the plugin, and values sent while the plugin is busy loading its settings
void hosted27 (const String& name)
{
    SharedResourcePointer<PluginHost> host; for (auto& x : host->entries()) if (x.name.equalsIgnoreCase (name))
    {
        String err; auto d = HostedModule::describe (x.path, err); if (d.empty()) { check (false, err); return; } auto p = make(); auto& r = p->rack; const auto in = testSignal (2048); Param::Ptr kept; auto m = r.addHosted (0, -1, d[0], err); auto* h = dynamic_cast<HostedModule*> (m.get()); check (h != nullptr && h->inst != nullptr, err); if (h == nullptr || h->inst == nullptr) return;
        int k = -1; for (int i = 0; i < h->mixIndex && k < 0; ++i) if (auto* q = h->inst->getParameters()[i]; q->isAutomatable() && ! q->isDiscrete() && ! q->isBoolean() && h->params[i]->def.name.isNotEmpty() && ! h->params[i]->def.name.containsIgnoreCase ("bypass")) k = i; if (k < 0) { check (false, "a continuous control"); return; } auto value = [&] { return h->inst->getParameters()[k]->getValue(); };
        WaitableEvent held, go; std::thread busy ([&] { const ScopedLock sl (h->inst->getCallbackLock()); held.signal(); go.wait (5000); }); held.wait (5000); const float before = value(), want = before > 0.5f ? 0.2f : 0.8f; const auto t0 = Time::getMillisecondCounterHiRes(); h->automate (k, want); const double waited = Time::getMillisecondCounterHiRes() - t0; const float during = value(); go.signal(); busy.join();
        check (waited < 5 && std::abs (during - before) < 1.0e-4f, "busy plugin: the audio thread does not wait"); run (*p, in, { 256 }); check (std::abs (value() - want) < 0.02f, name + ": the value arrives afterwards " + String (value(), 3) + " for " + String (want, 3));
        kept = h->params[k]; const auto shown = kept->def.text (0.5f); r.removeModule (h->id); m = nullptr; r.commit(); r.resetHistory(); run (*p, in, { 256 }); pump (400); kept->setBase (0.3f); const auto after = kept->def.text (0.5f); say (name + ": text of a kept knob \"" + shown + "\", after the plugin is gone \"" + after + "\""); check (after.isNotEmpty(), "a knob that outlives its plugin is harmless"); return;
    }
    check (false, name + " is not installed");
}
