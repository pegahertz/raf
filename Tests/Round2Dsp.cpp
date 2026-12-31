// 2.4: Poly Pitch Shifter, Spectral FX with scale lock, Erosion, OTT crossover
#include "ScaleLock.h"
#include "ProEq.h"
#include "Bench.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }

// Power spectrum with a Hann window; fold: 65536 samples, steps of 0.73 Hz at 48 kHz
struct Spec
{
    static constexpr int order = 16, N = 1 << order; std::vector<float> p; double sr;
    Spec (const std::vector<float>& x, int from, double rate = 48000) : p ((size_t) N / 2 + 1), sr (rate)
    {
        juce::dsp::FFT f (order); std::vector<float> d ((size_t) N * 2); for (int i = 0; i < N && from + i < (int) x.size(); ++i) d[(size_t) i] = x[(size_t) (from + i)] * (float) (0.5 - 0.5 * std::cos (tau * i / N));
        f.performRealOnlyForwardTransform (d.data(), true); for (size_t k = 0; k < p.size(); ++k) p[k] = d[2 * k] * d[2 * k] + d[2 * k + 1] * d[2 * k + 1];
    }
    double hz (size_t k) const { return (double) k * sr / N; }
    double band (double lo, double hi) const { double e = 0; for (size_t k = 0; k < p.size(); ++k) if (hz (k) >= lo && hz (k) <= hi) e += p[k]; return e; }
    double all() const { return band (10, sr / 2); }
};
double db10 (double r) { return 10 * std::log10 (jmax (1.0e-20, r)); }

// A three-note chord with five harmonics per note
const double chord[] { 220.0, 277.183, 329.628 };
Sig chordOf (double seconds, double ratio = 1)
{
    Sig s ((int) (48000 * seconds)); for (int i = 0; i < s.size(); ++i) { double x = 0; for (int c = 0; c < 3; ++c) for (int h = 1; h <= 5; ++h) x += 0.12 / h * std::sin (tau * chord[c] * ratio * h * i / 48000 + c + h); s.l[(size_t) i] = (float) x; s.r[(size_t) i] = 0.7f * (float) x; } return s;
}
struct Clean { double purity = 0, level = 0, worst = 0; };
Clean measure (const Sig& o, int from, double ratio)
{
    // Correct pitch: +-14 cents. In a chord two harmonics closer than 9 Hz (e.g. 1100 and 1108.7) are a single beating sound both to the ear and in the window
    const Spec s (o.l, from), want (chordOf (3, ratio).l, 0); double in = 0; Clean c; std::vector<bool> hit (s.p.size());
    for (double f : chord) for (int h = 1; h <= 5; ++h) { const double hz = f * ratio * h, tol = jmax (5.0, hz * 0.008); double e = 0, w = 0; for (size_t k = 0; k < s.p.size(); ++k) if (std::abs (s.hz (k) - hz) < tol) { e += s.p[k]; w += want.p[k]; if (! hit[k]) { in += s.p[k]; hit[k] = true; } } c.worst = jmax (c.worst, std::abs (db10 (e / w))); }
    c.purity = db10 (in / jmax (1.0e-20, s.all() - in)); c.level = db10 (s.all() / want.all()); return c;
}
}

void polyPitch()
{
    allocs = 0;
    {   // Chord: Poly does not produce the grainy modulation of Classic
        for (float st : { 7.0f, -5.0f, 12.0f, -12.0f })
        {
            const double ratio = std::pow (2.0, st / 12.0); Clean c[3];
            for (int mode = 0; mode < 3; ++mode) { One o ("pitch"); o.set ("mode", (float) mode); o.set ("semi", st); o.sync(); const auto y = o.go (chordOf (3)); check (finite (y), "sonlu"); c[mode] = measure (y, 60000, ratio); }
            say (String (st > 0 ? "+" : "") + String (roundToInt (st)) + " st akor, dogru perdedeki enerji / kalan: Classic " + String (c[0].purity, 1) + " dB, Poly " + String (c[1].purity, 1) + " dB, Poly Formant " + String (c[2].purity, 1) + " dB; Poly seviye farki " + String (c[1].level, 2) + " dB, en cok sapan harmonik " + String (c[1].worst, 2) + " dB");
            check (c[1].purity > 25, "Poly akor temiz " + String (st)); check (c[1].purity > c[0].purity + 15, "Poly, Classic'ten temiz " + String (st)); check (c[2].purity > 16, "Poly Formant akor temiz " + String (st)); check (std::abs (c[1].level) < 0.5, "Poly seviyesi " + String (c[1].level, 2)); check (c[1].worst < 3, "harmoniklerin dengesi " + String (c[1].worst, 2));
        }
    }
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {   // The reported latency is the engine's real latency
        One o ("pitch", sr); o.set ("fb", 0.0003f); /* keep the engine awake */ o.sync(); const int lat = o.lat(); Random rnd (3); Sig in ((int) (sr * 1.5)); float lp = 0; for (int i = 0; i < in.size(); ++i) { lp += 0.2f * (rnd.nextFloat() * 2 - 1 - lp); in.l[(size_t) i] = in.r[(size_t) i] = lp; } const auto y = o.go (in);
        int best = 0; double top = -1; const int a = (int) (sr * 0.7), n = (int) (sr * 0.5); for (int d = lat - 40; d <= lat + 40; ++d) { double xy = 0, xx = 0, yy = 0; for (int i = a; i < a + n; ++i) { const double u = in.l[(size_t) (i - d)], w = y.l[(size_t) i]; xy += u * w; xx += u * u; yy += w * w; } const double c = xy / std::sqrt (xx * yy); if (c > top) { top = c; best = d; } }
        say (String (roundToInt (sr)) + " Hz: gecikme " + String (lat) + " ornek (" + String (1000.0 * lat / sr, 1) + " ms), olculen " + String (best) + ", benzerlik " + String (top, 4)); check (best == lat && top > 0.98, "gecikme dogru bildiriliyor"); check (lat > 0, "Poly gecikmeli");
    }
    {   // Neutral: Delta is silent. Also after shifting and coming back
        for (int mode : { 1, 2 })
        {
            One o ("pitch"); o.set ("mode", (float) mode); o.sync(); o.m->delta = true; const auto in = testSignal (96000); const auto y = o.go (in); const float d = peak (y, 24000); say (String (mode == 1 ? "Poly" : "Poly Formant") + " 0 st / 0 ct Delta: " + String (dB (d), 1) + " dBFS"); check (dB (d) < -90, "notr Delta");
            o.set ("semi", 7); o.go (in); o.set ("semi", 0); o.go (in); const auto z = o.go (in); check (dB (peak (z, 24000)) < -90, "+7'den 0'a donunce Delta " + String (dB (peak (z, 24000)), 1));
        }
        One o ("pitch"); o.set ("mode", 0); o.sync(); check (o.lat() == 0, "Classic gecikmesiz");
    }
    {   // Timing: a setting is applied to the sound entering at that moment. With the latency removed the pitch changes exactly in place
        One o ("pitch"); o.sync(); const int lat = o.lat(), at = 48000, back = 96000; Host h; o.p->setPlayHead (&h); const auto in = sine (440, 168000, 0.3f); Sig y (in.size()); allocs = 0;
        for (int i = 0; i < in.size(); i += 256) { const int n = jmin (256, in.size() - i); if (i <= at && at < i + 256) o.set ("semi", 12); if (i <= back && back < i + 256) o.set ("semi", 0); AudioBuffer<float> b (4, n); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in.l.data() + i, n); MidiBuffer m; countAllocs = true; o.p->processBlock (b, m); countAllocs = false; h.advance (n); for (int k = 0; k < n; ++k) { y.l[(size_t) (i + k)] = b.getSample (0, k); y.r[(size_t) (i + k)] = b.getSample (1, k); } } o.p->setPlayHead (nullptr);
        auto level = [&] (double hz, int c) { double re = 0, im = 0; constexpr int half = 720; for (int i = -half; i < half; ++i) { const double w = 0.5 + 0.5 * std::cos (tau * i / (2 * half)), a = tau * hz * i / 48000; re += y.l[(size_t) (c + i)] * w * std::cos (a); im += y.l[(size_t) (c + i)] * w * std::sin (a); } return std::sqrt (re * re + im * im); };
        auto turn = [&] (int from, bool up) { for (int c = from - 9000; c < from + 9000; c += 24) if ((level (880, c) > level (440, c)) == up) return c; return -1; }; const int t1 = turn (at + lat, true) - at - lat, t2 = turn (back + lat, false) - back - lat;
        say ("perde degisimi, gecikme dusulunce: yukari " + String (t1 / 48.0, 1) + " ms, geri " + String (t2 / 48.0, 1) + " ms kaymayla duyuluyor"); check (std::abs (t1) < 48 * 22 && std::abs (t2) < 48 * 22, "ayar dogru ana uygulaniyor"); check (allocs == 0, "Poly: ses thread'inde bellek ayirma " + String (allocs)); const float k0 = kink (y, 20000, at), k1 = kink (y, at, 160000); check (k1 < 0.012f, "uyanma ve uyuma kliksiz " + String (k0, 5) + " / " + String (k1, 5)); say ("en sert kirilma: durgun " + String (k0, 5) + ", gecisler dahil " + String (k1, 5));
    }
    {   // Classic <-> Poly: the latency changes and the sound goes through a fade
        One o ("pitch"); o.set ("semi", 12); o.sync(); int calls = 0; Host h; o.p->setPlayHead (&h); const auto in = sine (220, 48000 * 6, 0.4f); Sig y (in.size()); allocs = 0; int mode = 1, lat0 = o.p->rack.getLatency();
        for (int i = 0; i + 256 <= in.size(); i += 256) { if (i % 48128 == 0 && i > 0) { mode ^= 1; o.set ("mode", (float) mode); o.p->rack.changed(); if (o.p->rack.getLatency() != lat0) { ++calls; lat0 = o.p->rack.getLatency(); } } AudioBuffer<float> b (4, 256); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in.l.data() + i, 256); MidiBuffer m; countAllocs = true; o.p->processBlock (b, m); countAllocs = false; h.advance (256); for (int k = 0; k < 256; ++k) { y.l[(size_t) (i + k)] = b.getSample (0, k); y.r[(size_t) (i + k)] = b.getSample (1, k); } } o.p->setPlayHead (nullptr);
        int where = 0; float top = 0; for (int i = 30002; i < y.size() - 300; ++i) if (const float k = std::abs (y.l[(size_t) i] - 2 * y.l[(size_t) i - 1] + y.l[(size_t) i - 2]); k > top) { top = k; where = i; } say ("en sert kirilma " + String (where % 48128 / 48.0, 1) + " ms sonra, gecis " + String (where / 48128)); const float natural = kink (y, 30000, 47000), all = kink (y, 30000, y.size() - 300); say ("mod gecisi: " + String (calls) + " gecikme bildirimi, kirilma " + String (natural, 5) + " -> " + String (all, 5)); check (calls == 5, "her geciste gecikme bildiriliyor"); check (all < 0.02f, "mod gecisi kliksiz " + String (all, 5)); check (allocs == 0, "mod gecisi: bellek ayirma " + String (allocs)); check (peak (y) < 0.6f, "mod gecisinde patlama yok " + String (peak (y), 2));
    }
    {   // Formant: at +7 Poly moves the resonance up, Poly Formant leaves it in place; the Formant setting shifts it separately
        Sig in (48000 * 3); double ph = 0; juce::dsp::IIR::Filter<float> res; res.coefficients = juce::dsp::IIR::Coefficients<float>::makeBandPass (48000, 800, 4); for (int i = 0; i < in.size(); ++i) { ph += 110.0 / 48000; ph -= std::floor (ph); in.l[(size_t) i] = in.r[(size_t) i] = res.processSample ((float) (2 * ph - 1)); }
        auto centre = [&] (int mode, float form) { One o ("pitch"); o.set ("mode", (float) mode); o.set ("semi", 7); o.set ("form", form); o.sync(); const auto y = o.go (in); const Spec s (y.l, 60000); double a = 0, b = 0; for (size_t k = 0; k < s.p.size(); ++k) if (s.hz (k) > 150 && s.hz (k) < 6000) { a += std::log2 (s.hz (k)) * s.p[k]; b += s.p[k]; } return std::pow (2.0, a / b); };
        const double src = [&] { const Spec s (in.l, 60000); double a = 0, b = 0; for (size_t k = 0; k < s.p.size(); ++k) if (s.hz (k) > 150 && s.hz (k) < 6000) { a += std::log2 (s.hz (k)) * s.p[k]; b += s.p[k]; } return std::pow (2.0, a / b); }(), plain = centre (1, 0), keep = centre (2, 0), up = centre (2, 7), down = centre (2, -7);
        say ("rezonans " + String (roundToInt (src)) + " Hz, +7 st: Poly " + String (roundToInt (plain)) + ", Poly Formant " + String (roundToInt (keep)) + ", Formant +7 " + String (roundToInt (up)) + ", -7 " + String (roundToInt (down))); check (plain > src * 1.35, "Poly formanti tasir"); check (std::abs (std::log2 (keep / src)) < 0.2, "Poly Formant formanti korur"); check (up > keep * 1.2 && down < keep * 0.85, "Formant ayari");
    }
    {   // Feedback stays bounded, also after a long time
        for (float st : { 12.0f, -7.0f, 0.0f }) { One o ("pitch"); o.set ("semi", st); o.set ("fb", 1); o.sync(); Sig in (48000 * 8); const auto t = testSignal (48000); std::copy (t.l.begin(), t.l.end(), in.l.begin()); std::copy (t.r.begin(), t.r.end(), in.r.begin()); const auto y = o.go (in); check (finite (y) && peak (y) < 2.5f, "Feedback " + String (st) + " tepe " + String (peak (y), 2)); check (rms (y, 48000 * 2, 48000 * 3) > 0.001f, "Feedback duyuluyor"); }
    }
    {   // Old saves are Classic, newly added ones Poly
        One o ("pitch"); auto* m = o.m->find ("mode"); check ((int) m->def.toValue (m->base) == 1, "yeni modul Poly"); auto t = o.p->rack.toTree (false); check ((int) t["version"] == kStateVersion, "state version"); auto old = t.createCopy(); old.setProperty ("version", 4, nullptr); for (auto lane : old) if (lane.hasType ("LANE")) for (auto x : lane) if (x["type"].toString() == "pitch") { x.removeProperty ("p_mode", nullptr); x.removeProperty ("p_form", nullptr); }
        auto q = make(); q->rack.fromTree (old); auto* e = q->rack.lane (0).modules[0]->find ("mode"); check ((int) e->def.toValue (e->base) == 0 && q->rack.getLatency() == 0, "eski proje Classic, gecikmesiz"); auto z = make(); z->rack.fromTree (t); e = z->rack.lane (0).modules[0]->find ("mode"); check ((int) e->def.toValue (e->base) == 1 && z->rack.getLatency() == o.p->rack.getLatency(), "yeni proje Poly");
        const char* const order[] { "semi", "cent", "grain", "fb", "mix", "mode", "form" }; for (int i = 0; i < 7; ++i) check (o.m->params[i]->def.id == order[i], "ayar sirasi " + String (order[i])); check (o.m->params[2]->def.condId == "mode" && o.m->params[2]->def.condMet (0) && ! o.m->params[2]->def.condMet (1), "Grain yalnizca Classic'te"); check (m->def.noMod, "Mode'a modulator baglanamaz");
        // Undo brings the latency back as well
        o.p->rack.commit(); const int lat = o.p->rack.getLatency(); m->setBase (0); o.p->rack.commit(); check (o.p->rack.getLatency() == 0, "Classic: gecikme 0"); o.p->rack.undo(); check (o.p->rack.getLatency() == lat, "geri alma Poly'ye doner");
        for (int i = 1; i < 15; ++i) { auto f = make(); Presets::loadFactory (f->rack, i); for (int l = 0; l < kNumLanes; ++l) for (auto* x : f->rack.lane (l).modules) if (x->type == "pitch") check (x->find ("mode")->base.load() < 0.1f, getFactoryPresets()[(size_t) i].name + ": hazir patch Classic kaldi"); }
    }
    {   // CPU: almost free while asleep, no pile-up in a single block while running
        auto cost = [] (int mode, float st, double& worst) { One o ("pitch"); o.set ("mode", (float) mode); o.set ("semi", st); o.sync(); const auto in = chordOf (3); Host h; o.p->setPlayHead (&h); double sum = 0; std::vector<double> t; for (int i = 0; i + 64 <= in.size(); i += 64) { AudioBuffer<float> b (4, 64); b.clear(); b.copyFrom (0, 0, in.l.data() + i, 64); b.copyFrom (1, 0, in.r.data() + i, 64); MidiBuffer m; const double a = Time::getMillisecondCounterHiRes(); o.p->processBlock (b, m); const double d = Time::getMillisecondCounterHiRes() - a; h.advance (64); if (i > 48000) { sum += d; t.push_back (d); } } o.p->setPlayHead (nullptr); std::sort (t.begin(), t.end()); worst = t[t.size() * 99 / 100] / (64000.0 / 48000 / 1.0) * 100; return sum / ((double) t.size() * 64 / 48.0) * 100; };
        double w[4]; const double classic = cost (0, 7, w[0]), idle = cost (1, 0, w[1]), on = cost (1, 7, w[2]), form = cost (2, 7, w[3]); say ("CPU (tek cekirdek, 64'luk blok), ortalama / en agir %1: Classic " + String (classic, 2) + " / " + String (w[0], 1) + "%, Poly 0 st " + String (idle, 2) + " / " + String (w[1], 1) + "%, Poly " + String (on, 2) + " / " + String (w[2], 1) + "%, Poly Formant " + String (form, 2) + " / " + String (w[3], 1) + "%"); check (idle < on * 0.4, "0 st'de motor uyur");
    }
}

//==============================================================================
// Spectral FX: scale / chord lock
static Sig pinkNoise (int n, int seed)
{
    Random a (seed); Sig s (n); for (auto* v : { &s.l, &s.r }) { float b[7] {}; for (auto& x : *v) { const float w = a.nextFloat() * 2 - 1; b[0] = 0.99886f * b[0] + w * 0.0555179f; b[1] = 0.99332f * b[1] + w * 0.0750759f; b[2] = 0.969f * b[2] + w * 0.153852f; b[3] = 0.8665f * b[3] + w * 0.3104856f; b[4] = 0.55f * b[4] + w * 0.5329522f; b[5] = -0.7616f * b[5] - w * 0.016898f; x = 0.06f * (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362f); b[6] = w * 0.115926f; } } return s;
}
void scaleLock()
{
    { One o ("spect"); const char* const ids[] { "frz", "blur", "shift", "prism", "form", "tilt", "gate", "mix", "scale", "root", "lock" }; bool same = o.m->params.size() == 11; for (int i = 0; i < 11 && same; ++i) same = o.m->params[i]->def.id == ids[i]; check (same, "ilk sekiz ayarin sirasi ayni, yeniler sonda"); check (o.m->find ("scale")->base < 0.01f, "Scale varsayilani Off"); check (o.m->find ("root")->def.condId == "scale" && ! o.m->find ("root")->def.condMet (0) && o.m->find ("root")->def.condMet (13), "Root yalnizca gam secilince"); }
    // Energy of the allowed semitones (+-50 cents) / the others
    const auto in = pinkNoise (48000 * 8, 3); constexpr int order = 16, M = 1 << order; juce::dsp::FFT fft (order); auto split = [&] (const Sig& y, int scale, int root, std::vector<double>* octaves) { double ok = 0, bad = 0; std::vector<double> oo (11), ob (11); std::vector<float> d ((size_t) M * 2); for (int part = 0; part < 4; ++part) { std::fill (d.begin(), d.end(), 0.0f); const int from = 48000 + part * M; for (int i = 0; i < M; ++i) d[(size_t) i] = y.l[(size_t) (from + i)] * (0.5f - 0.5f * std::cos ((float) (tau * i / M))); fft.performFrequencyOnlyForwardTransform (d.data()); for (int k = 1; k < M / 2; ++k) { const double hz = k * 48000.0 / M; if (hz < 45 || hz > 16000) continue; const double e = (double) d[(size_t) k] * d[(size_t) k], m = 69 + 12 * std::log2 (hz / 440); const int n = (int) std::lround (m); const size_t oct = (size_t) jlimit (0, 10, n / 12); if (ScaleLock::allows (scale, root, n)) { ok += e; oo[oct] += e; } else { bad += e; ob[oct] += e; } } } if (octaves) { octaves->clear(); for (size_t i = 0; i < 11; ++i) octaves->push_back (10 * std::log10 ((oo[i] + 1.0e-12) / (ob[i] + 1.0e-12))); } return 10 * std::log10 (ok / bad); };
    const auto names = ScaleLock::scaleNames(), roots = ScaleLock::rootNames();
    for (auto [scale, root] : { std::pair { 7, 0 }, { 8, 9 }, { 1, 0 }, { 2, 9 }, { 6, 4 }, { 10, 2 }, { 12, 7 }, { 13, 0 } })
    {
        One o ("spect"); o.set ("scale", (float) scale); o.set ("root", (float) root); const auto y = o.go (in); std::vector<double> oct; const double before = split (in, scale, root, nullptr), after = split (y, scale, root, &oct); String per; for (size_t i = 2; i < 10; ++i) per << roundToInt (oct[i]) << " "; check (after > 15 && finite (y), names[scale] + ": " + String (after, 1) + " dB"); std::cout << "param " << (roots[root] + " " + names[scale]).paddedRight (' ', 14) << " pembe gurultu: once " << String (before, 1) << " dB, kilitli " << String (after, 1) << " dB   oktavlar " << per << "  seviye " << String (dB (rms (y, 48000, 300000) / rms (in, 48000, 300000)), 1) << " dB" << std::endl;
    }
    auto toneAt = [] (const Sig& y, double hz) { double best = 0, at = 0; for (double f = hz * 0.93; f < hz * 1.07; f *= 1.0003) { double re = 0, im = 0; for (int i = 0; i < 48000; ++i) { const double w = 0.5 - 0.5 * std::cos (tau * i / 48000), a = tau * f * i / 48000; re += w * y.l[(size_t) (48000 + i)] * std::cos (a); im += w * y.l[(size_t) (48000 + i)] * std::sin (a); } const double m = std::sqrt (re * re + im * im) / 12000; if (m > best) { best = m; at = f; } } return std::pair { at, best }; };
    auto tone = [] (double hz, float g) { Sig s (110000); for (int i = 0; i < s.size(); ++i) s.l[(size_t) i] = s.r[(size_t) i] = g * (float) std::sin (tau * hz * i / 48000); return s; };
    // A sound in tune passes unchanged, one out of tune is pulled to the nearest allowed note. A Minor: A4 = 440, A3 = 220, E7 = 2637
    for (double hz : { 110.0, 220.0, 440.0, 2637.02, 7040.0 }) { One o ("spect"); o.set ("scale", 2); o.set ("root", 9); const auto x = tone (hz, 0.5f), y = o.go (x); const auto [f, a] = toneAt (y, hz); double err = 0; for (int i = 60000; i < 100000; ++i) { const double e = y.l[(size_t) i] - x.l[(size_t) (i - 2047)]; err += e * e; } const float resid = dB (std::sqrt (err / 40000) / 0.3536); check (std::abs (1200 * std::log2 (f / hz)) < 3 && std::abs (dB (a / 0.5)) < 0.5f, "akortlu ton " + String (hz, 1) + " Hz korunur"); std::cout << "param akortlu " << String (hz, 1) << " Hz -> " << String (f, 1) << " Hz, seviye " << String (dB (a / 0.5), 2) << " dB, girisle fark " << String (resid, 1) << " dB" << std::endl; }
    for (auto [hz, want] : { std::pair { 225.0, 220.0 }, { 450.0, 440.0 }, { 452.0, 440.0 }, { 3000.0, 2959.955 }, { 6000.0, 5919.91 } }) { One o ("spect"); o.set ("scale", hz > 2900 ? 1.0f : 2.0f); o.set ("root", hz > 2900 ? 2.0f : 9.0f); const auto [f, a] = toneAt (o.go (tone (hz, 0.5f)), want); check (std::abs (1200 * std::log2 (f / want)) < 4 && dB (a / 0.5) > -7, "akortsuz ton cekilir " + String (hz, 1) + " -> " + String (f, 1)); std::cout << "param akortsuz " << String (hz, 1) << " Hz -> " << String (f, 1) << " Hz (izinli nota " << String (want, 1) << "), seviye " << String (dB (a / 0.5), 1) << " dB" << std::endl; }
    // Lock strength: 0% touches nothing, smooth in between
    { One a ("spect"), b ("spect"); b.set ("scale", 7); b.set ("lock", 0); const auto p = a.go (in), q = b.go (in); float d = 0; for (int i = 0; i < p.size(); ++i) d = jmax (d, std::abs (p.l[(size_t) i] - q.l[(size_t) i])); check (exactlyEqual (d, 0.0f), "Lock %0: ayni ses"); double was = split (p, 7, 0, nullptr); String s (was, 1); for (float k : { 0.25f, 0.5f, 0.75f, 1.0f }) { One o ("spect"); o.set ("scale", 7); o.set ("lock", k); const double now = split (o.go (in), 7, 0, nullptr); check (now > was, "Lock arttikca gam disi azalir"); was = now; s << " / " << String (now, 1); } std::cout << "param Lock 0 / 25 / 50 / 75 / 100: " << s << " dB" << std::endl; }
    // Move everything at once: no allocation, no overflow, no NaN
    { One o ("spect"); auto& r = o.p->rack; int k = 0; for (auto* q : o.m->params) if (q->def.id != "mix") { auto f = r.addModulator ("lfo"); f->find ("sync")->setBase (0); f->find ("rate")->setValue (0.7f + 1.3f * (float) k++); r.connect (f->id, o.m->id, q->def.id, 0.5f); } o.set ("scale", 5); r.changed(); allocs = 0; const auto y = o.go (in); check (allocs == 0, "ses thread'inde bellek ayrilmadi"); check (finite (y) && peak (y) < 4, "hizli modulasyon tepe " + String (peak (y), 2)); }
    { One off ("spect"), on ("spect"); on.set ("scale", 1); double a = 1e9, b = 1e9; for (int i = 0; i < 5; ++i) { double x = 0; run (*off.p, in, { 512 }, false, &x); a = jmin (a, x); x = 0; run (*on.p, in, { 512 }, false, &x); b = jmin (b, x); } std::cout << "param CPU Spectral FX %" << String (a / 8 * 100, 2) << ", gam kilidiyle %" << String (b / 8 * 100, 2) << std::endl; timing (b / 8 < 0.05, "CPU"); }
}

//==============================================================================
// Pro EQ solo: the filter makes no steps while the frequency of the soloed band moves fast
void soloSweep()
{
    // A 200 Hz sine goes through the solo of a band swept between 300 Hz and 6 kHz by a 6 Hz LFO. Stepped coefficients would leave a hiss at multiples of 1.5 kHz (48000 / 32)
    const auto in = sine (200, 48000 + 65536 + 4800, 0.5f); auto hiss = [] (const std::vector<float>& x) { const Spec s (x, 48000); return db10 (s.band (3000, 20000) / s.all()); };
    One o ("proeq"); o.band (1, eq::bell, 1340, 0, 1); auto& q = dynamic_cast<ProEq&> (*o.m); auto& r = o.p->rack; auto f = r.addModulator ("lfo"); f->find ("sync")->setBase (0); f->find ("rate")->setValue (6); r.connect (f->id, o.m->id, "b1_freq", 0.45f); q.solo = 0; r.changed(); allocs = 0; const auto y = o.go (in, 512);
    // The same sweep the old way (coefficients jumping every 32 samples) and the new way
    std::vector<float> a (in.l.size()), b (a.size()); ::dsp::SvfCoef ca, cb; ::dsp::SvfState sa, sb; for (size_t i = 0; i < a.size(); i += 32) { const float hz = 1340 * std::exp2 (2.1f * (float) std::sin (tau * 6 * (double) i / 48000)); ca.set (::dsp::tanHz (hz, 48000), 1); cb.to (hz, 1, 48000, 32); for (size_t k = i; k < jmin (a.size(), i + 32); ++k) { sa.tick (ca, in.l[k]); a[k] = sa.bp * ca.k; cb.next(); sb.tick (cb, in.l[k]); b[k] = sb.bp * cb.k; } }
    const double now = hiss (y.l), was = hiss (a), ideal = hiss (b); say ("solo suzgecinin tislamasi: basamakli " + String (was, 1) + " dB, yumusatilmis " + String (ideal, 1) + " dB, Pro EQ " + String (now, 1) + " dB"); check (now < was - 15, "solo basamaksiz " + String (now, 1)); check (allocs == 0 && finite (y), "bellek ayirma yok");
    // Range: the region heard in solo is the one that glows on screen (-3 dB points)
    { One e ("proeq"); e.band (1, eq::bell, 1000, 0, 1); /* 0 dB: only the solo filter is measured */ auto& x = dynamic_cast<ProEq&> (*e.m); x.solo = 0; e.sync(); e.go (Sig (4800)); const auto h = e.go (impulse (48000, 100)); for (double hz : { 618.0, 1618.0 }) { const double g = 20 * std::log10 (response (h.l, hz, 48000, 0.25) / response (h.l, 1000, 48000, 0.25)); check (std::abs (g + 3) < 0.4, "solo araliginin kenari " + String (hz, 0) + " Hz: " + String (g, 2) + " dB"); } }
}

//==============================================================================
// Erosion: audio-rate phase modulation over a short delay
void erosion()
{
    { One o ("erosion"); const char* const ids[] { "mode", "freq", "width", "amt", "mix" }; bool same = o.m->params.size() == 5; for (int i = 0; i < 5 && same; ++i) same = o.m->params[i]->def.id == ids[i]; check (same, "ayarlar ve siralari"); auto& w = o.m->find ("width")->def; check (w.condId == "mode" && ! w.condMet (0) && w.condMet (1) && w.condMet (2), "Width yalnizca gurultude"); check (o.lat() == 0, "gecikme bildirilmez"); check (getModuleCategory ("erosion") == "Distortion", "kategori"); }
    // Sine: the sidebands of a 1 kHz tone must follow the Bessel coefficients. Index = 2 pi f T
    for (float amt : { 0.3f, 0.6f, 1.0f })
    {
        One o ("erosion"); o.set ("mode", 0); o.set ("freq", 200); o.set ("amt", amt); const auto y = o.go (sine (1000, 96000 + 65536, 0.5f)); const Spec s (y.l, 60000); const double index = tau * 1000 * 0.0006 * amt * amt; double ref = 0, worst = 0; for (int k = 0; k < 6; ++k) ref += (k ? 2 : 1) * std::pow (std::cyl_bessel_j (k, index), 2); double got[6]; double all = 0; for (int k = 0; k < 6; ++k) { got[k] = s.band (1000 + k * 200 - 30, 1000 + k * 200 + 30); all += (k ? 2 : 1) * got[k]; }
        String t; for (int k = 0; k < 4; ++k) { const double want = db10 (std::pow (std::cyl_bessel_j (k, index), 2) / ref), have = db10 (got[k] / all); if (want > -40) worst = jmax (worst, std::abs (want - have)); t << " " << String (have, 1) << " (" << String (want, 1) << ")"; } say ("Sine %" + String (roundToInt (amt * 100)) + ", faz indisi " + String (index, 2) + ": tasiyici ve ilk uc yan bant, dB (kuram):" + t); check (worst < 0.5, "yan bantlar kuramdaki gibi " + String (worst, 2));
    }
    // Wide Noise: true stereo from a mono sound; Noise and Sine stay mono
    { Sig in = testSignal (96000); in.r = in.l; for (int mode = 0; mode < 3; ++mode) { One o ("erosion"); o.set ("mode", (float) mode); o.set ("freq", 4000); o.set ("amt", 1); const auto y = o.go (in); double d = 0, m = 0; for (int i = 24000; i < 96000; ++i) { d += std::pow (y.l[(size_t) i] - y.r[(size_t) i], 2); m += std::pow (y.l[(size_t) i], 2); } const float side = dB (std::sqrt (d / 72000)), mid = dB (std::sqrt (m / 72000)); say (String (mode == 0 ? "Sine" : mode == 1 ? "Noise" : "Wide Noise") + ": mono giristen L-R " + String (side, 1) + " dBFS (L " + String (mid, 1) + ")"); check (mode == 2 ? side > -20 : side < -120, "stereo fark " + String (mode)); } }
    // The strength of the noise does not depend on Freq and Width: the filter's gain is balanced
    { double lo = 1e9, hi = -1e9; for (float hz : { 300.0f, 2000.0f, 9000.0f }) for (float q : { 0.3f, 1.0f, 8.0f }) { One o ("erosion"); o.set ("freq", hz); o.set ("width", q); o.set ("amt", 0.3f); o.m->delta = true; const double d = dB (rms (o.go (sine (1000, 144000, 0.5f)), 48000, 144000)); lo = jmin (lo, d); hi = jmax (hi, d); } say ("Noise siddeti, 9 Freq/Width bilesiminde " + String (lo, 1) + " .. " + String (hi, 1) + " dBFS"); check (hi - lo < 4, "siddet dengeli " + String (hi - lo, 1)); }
    // Neutral: at Amount 0 and at Mix 0 the sound passes unchanged and Delta is silent
    for (const char* id : { "amt", "mix" }) for (int mode = 0; mode < 3; ++mode) { One o ("erosion"); o.set ("mode", (float) mode); o.set ("amt", 0.8f); o.set (id, 0); o.m->delta = true; const auto in = testSignal (96000); const float d = dB (peak (o.go (in), 24000)); check (d < -120, String ("notr Delta, ") + id + " 0: " + String (d, 1)); o.set (id, 1); o.go (in); o.set (id, 0); o.go (in); const float e = dB (peak (o.go (in), 24000)); check (e < -120, String ("acip kapatinca Delta, ") + id + ": " + String (e, 1)); if (mode == 1) say (String ("notr Delta (") + id + " 0) " + String (d, 1) + " dBFS, acip kapattiktan sonra " + String (e, 1)); }
    // No comb filter with Mix in the middle: the spectrum of white noise stays flat
    { Random rnd (5); Sig in (48000 * 6); for (int i = 0; i < in.size(); ++i) in.l[(size_t) i] = in.r[(size_t) i] = 0.2f * (rnd.nextFloat() * 2 - 1); One o ("erosion"); o.set ("mode", 0); o.set ("freq", 50); o.set ("amt", 0.35f); o.set ("mix", 0.5f); const auto y = o.go (in); const Spec a (in.l, 100000), b (y.l, 100000); double off = 0; String t; for (double f = 500; f < 12000; f *= 1.5) { const double d = db10 (b.band (f, f * 1.5) / a.band (f, f * 1.5)); double want = 0; for (int i = 0; i < 64; ++i) want += (1 + std::cyl_bessel_j (0, tau * f * (1 + (i + 0.5) / 128) * 0.0006 * 0.35 * 0.35)) / 128; /* the vibration's own reduction: (1 + J0) / 2 */ off = jmax (off, f * 1.5 < 6000 ? std::abs (d - db10 (want)) : jmax (0.0, std::abs (d - db10 (want)) - 0.5)); /* the treble loss of the cubic read adds up at the top */ t << String (d, 1) << " (" << String (db10 (want), 1) << ") "; } say ("Mix %50, 500 Hz'den 12 kHz'e bant kazanclari (ortalama gecikmesi esit iki yolun kurami): " + t + "dB"); check (off < 0.15, "temiz ve titreyen yol hizali " + String (off, 2)); }
    // Mode changes and Amount moves do not click
    { One o ("erosion"); o.set ("mode", 0); o.set ("freq", 40); o.set ("amt", 0.5f); const auto in = sine (220, 256 * 700, 0.4f); Sig y (in.size()); Host h; o.p->setPlayHead (&h); int k = 0; allocs = 0; for (int i = 0; i + 256 <= in.size(); i += 256, ++k) { if (k > 100 && k % 50 == 0) o.set ("mode", (float) ((k / 50) % 3)); if (k > 100 && k % 70 == 0) o.set ("amt", (k / 70) % 2 ? 0.0f : 0.5f); AudioBuffer<float> b (4, 256); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in.l.data() + i, 256); MidiBuffer m; countAllocs = true; o.p->processBlock (b, m); countAllocs = false; h.advance (256); for (int s = 0; s < 256; ++s) { y.l[(size_t) (i + s)] = b.getSample (0, s); y.r[(size_t) (i + s)] = b.getSample (1, s); } } o.p->setPlayHead (nullptr); const float step = [&] { float m = 0; for (int i = 3000; i < y.size() - 300; ++i) m = jmax (m, std::abs (y.l[(size_t) i] - y.l[(size_t) i - 1])); return m; }(); say ("mod ve Amount degisimlerinde en buyuk ornek farki " + String (step, 4) + " (girisin kendisi 0.0115)"); check (step < 0.06f, "kliksiz " + String (step, 4)); check (allocs == 0, "bellek ayirma yok"); }
    // Extremes: finite and bounded at every sample rate, at the deepest setting, under fast modulation
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (int mode = 0; mode < 3; ++mode) { One o ("erosion", sr); auto& r = o.p->rack; for (const char* id : { "freq", "width", "amt", "mix" }) { auto f = r.addModulator ("lfo"); f->find ("sync")->setBase (0); f->find ("rate")->setValue (23); r.connect (f->id, o.m->id, id, 1); } o.set ("mode", (float) mode); o.set ("amt", 1); r.changed(); allocs = 0; const auto y = o.go (testSignal ((int) sr)); check (finite (y) && peak (y) < 1.8f && allocs == 0, "uclar " + String (sr) + " / " + String (mode) + ": tepe " + String (peak (y), 2)); }
    { for (int mode = 0; mode < 3; ++mode) { One o ("erosion"); o.set ("mode", (float) mode); double best = 1e9; const auto in = testSignal (48000 * 4); for (int i = 0; i < 4; ++i) { double x = 0; run (*o.p, in, { 512 }, false, &x); best = jmin (best, x); } say ("CPU Erosion mod " + String (mode) + ": %" + String (best / 4 * 100, 2)); timing (best / 4 < 0.01, "CPU"); } }
}

//==============================================================================
// Multiband OTT: crossovers smoothed per sample
void ottSweep()
{
    { One o ("multi"); auto* m = o.m->find ("smooth"); check (o.m->params.size() == 13 && o.m->params[10].get() == m && m->base > 0.5f && m->def.hidden && m->def.noMod, "yeni modul yumusak, ayar kartta gorunmez"); auto t = o.p->rack.toTree (false); auto old = t.createCopy(); old.setProperty ("version", 4, nullptr); for (auto lane : old) if (lane.hasType ("LANE")) for (auto x : lane) x.removeProperty ("p_smooth", nullptr); auto q = make(); q->rack.fromTree (old); check (q->rack.lane (0).modules[0]->find ("smooth")->base < 0.5f, "2.3 ve oncesi projede kapali acilir"); auto s = make(); s->rack.fromTree (t); check (s->rack.lane (0).modules[0]->find ("smooth")->base > 0.5f, "yeni proje yumusak kalir"); auto z = make(); z->rack.fromTree (q->rack.toTree (false)); check (z->rack.lane (0).modules[0]->find ("smooth")->base < 0.5f, "eski proje yeniden kaydedilince de kapali"); }
    // With the crossovers at rest both splitters sound the same
    { Sig out[2]; for (int k = 0; k < 2; ++k) { One o ("multi"); o.set ("smooth", (float) k); o.set ("depth", 0.7f); o.set ("lg", 5); o.set ("hg", -4); o.set ("f1", 180); o.sync(); out[k] = o.go (testSignal (96000)); } const float d = diff (out[0], out[1]); say ("OTT, kesimler dururken eski / yeni ayirici farki " + String (dB (d), 1) + " dBFS"); check (dB (d) < -75, "duragan ses ayni " + String (dB (d), 1)); }
    // Sweep: at Depth 0 the sum is an all-pass; while an LFO moves the crossover, steps leave a whine at multiples of 1.5 kHz (48000 / 32)
    struct Case { const char* id; double tone; float rate; }; for (auto [id, tone, rate] : { Case { "f1", 200, 8 }, Case { "f1", 200, 30 }, Case { "f2", 2500, 8 }, Case { "f2", 2500, 30 } })
    {
        double hiss[3]; for (int k = 0; k < 2; ++k)
        {
            One o ("multi"); o.set ("smooth", (float) k); o.set ("depth", 0); auto& f = *o.m->find (id); f.setBase (0.5f); auto& r = o.p->rack; auto l = r.addModulator ("lfo"); l->find ("sync")->setBase (0); l->find ("rate")->setValue (rate); r.connect (l->id, o.m->id, id, 0.5f); r.changed(); allocs = 0; const auto y = o.go (sine (tone, 48000 + 65536 + 4800, 0.5f), 512); const Spec s (y.l, 48000); const double span = jmax (tone * 0.6, 40.0 * rate); hiss[k] = db10 ((s.band (20, tone - span) + s.band (tone + span, 22000)) / s.all()); check (allocs == 0 && finite (y), "bellek ayirma yok");
        }
        say (String (id) + " " + String (roundToInt (rate)) + " Hz LFO ile bastan sona geziyor, " + String (roundToInt (tone)) + " Hz sinus: tislama eski " + String (hiss[0], 1) + " dB, yumusak " + String (hiss[1], 1) + " dB");         // Criterion: the same sweep with a splitter whose target is renewed at every sample (no chunks at all). If the remaining energy is the sweep's own sidebands both come out the same
        { const bool low = String (id) == "f1"; const float a = low ? 40.0f : 1000.0f, b = low ? 600.0f : 10000.0f; ::dsp::Crossover x; const auto in = sine (tone, 48000 + 65536 + 4800, 0.5f); std::vector<float> y (in.l.size()); for (size_t i = 0; i < y.size(); ++i) { const float hz = a * std::pow (b / a, 0.5f + 0.5f * (float) std::sin (tau * rate * (double) i / 48000)), k[3] { low ? hz : 100.0f, low ? 2500.0f : hz, 0 }; float p[3], q[3], dl = in.l[i], dr = dl; float *l[3] { p, p + 1, p + 2 }, *r[3] { q, q + 1, q + 2 }; x.process (3, k, 48000, &in.l[i], &in.l[i], l, r, &dl, &dr, 1); y[i] = p[0] + p[1] + p[2]; } const Spec s (y, 48000); const double span = jmax (tone * 0.6, 40.0 * rate); hiss[2] = db10 ((s.band (20, tone - span) + s.band (tone + span, 22000)) / s.all()); }
        say ("    kesintisiz tarama " + String (hiss[2], 1) + " dB"); check (hiss[1] < jmax (-80.0, hiss[2] + 3) && hiss[1] < hiss[0] - 15, String (id) + " taramasi basamaksiz " + String (hiss[1], 1));
    }
    // Delta: leaves only the dynamics during a sweep too
    { One o ("multi"); o.set ("depth", 0); auto& r = o.p->rack; auto l = r.addModulator ("lfo"); l->find ("sync")->setBase (0); l->find ("rate")->setValue (12); r.connect (l->id, o.m->id, "f1", 0.5f); r.connect (l->id, o.m->id, "f2", -0.5f); o.m->delta = true; r.changed(); const auto y = o.go (testSignal (96000)); const float d = dB (peak (y, 24000)); say ("OTT notr Delta, kesimler gezerken " + String (d, 1) + " dBFS"); check (d < -120, "Delta temiz " + String (d, 1)); }
    // Switching from old to new while playing does not click
    for (const bool delta : { false, true }) for (const float to : { 1.0f, 0.0f })
    {
        One o ("multi"); o.set ("smooth", 1 - to); o.m->delta = delta; o.sync(); const auto in = sine (110, 72000, 0.5f); std::vector<float> y; Host h; o.p->setPlayHead (&h); allocs = 0; for (int i = 0; i + 256 <= in.size(); i += 256) { if (i == 48128) o.m->find ("smooth")->setBase (to); AudioBuffer<float> b (4, 256); b.clear(); b.copyFrom (0, 0, in.l.data() + i, 256); b.copyFrom (1, 0, in.r.data() + i, 256); MidiBuffer m; countAllocs = true; o.p->processBlock (b, m); countAllocs = false; h.advance (256); y.insert (y.end(), b.getReadPointer (0), b.getReadPointer (0) + 256); } o.p->setPlayHead (nullptr);
        auto bend = [&] (size_t a, size_t b) { float t = 0; for (size_t i = a; i < b; ++i) t = jmax (t, std::abs (y[i] - 2 * y[i - 1] + y[i - 2])); return t; }; const float before = bend (38000, 48000), during = bend (48000, 56000); say (String (delta ? "Delta acikken " : "") + (to > 0 ? "eskiden yeniye" : "yeniden eskiye") + " gecis: en keskin kirilma " + String (during, 5) + " (gecis yokken " + String (before, 5) + ")"); check (during < before * 1.5f + 0.0005f, "ayirici degisimi duyulmaz " + String (during, 5)); check (allocs == 0, "geciste bellek ayirma yok");
    }
    { One a ("multi"), b ("multi"); b.set ("smooth", 0); a.sync(); b.sync(); const auto in = testSignal (48000 * 4); auto cost = [&] (One& o) { double best = 1.0e9; for (int k = 0; k < 5; ++k) { const double t0 = Time::getMillisecondCounterHiRes(); o.go (in, 512); best = jmin (best, Time::getMillisecondCounterHiRes() - t0); } return best / 40; }; const double x = cost (a), y = cost (b); say ("OTT islemci payi: eski %" + String (y, 2) + ", yumusak %" + String (x, 2)); timing (x < y + 0.4, "yuk artmadi"); }
}

//==============================================================================
// Master Match: one-shot loudness matching
void loudMatch()
{
    struct Rig
    {
        std::unique_ptr<RafProcessor> p = make(); Host h; int64 at = 0; const Sig in = testSignal (48000 * 4); double a = 0, b = 0; ::dsp::Biquad s[4], q[4]; double blockMs = 0; int blocks = 0; Rig() { p->setPlayHead (&h); for (int c = 0; c < 4; ++c) kWeighting (48000, s[c], q[c]); } ~Rig() { p->setPlayHead (nullptr); }
        void add (int lane, const char* type, std::initializer_list<std::pair<const char*, float>> v) { auto m = p->rack.addInternal (lane, -1, type); for (auto& x : v) m->find (x.first)->setValue (x.second); } void ready() { p->rack.changed(); p->rack.commit(); p->rack.resetHistory(); allocs = 0; }
        float out() const { auto& o = *p->rack.master->params[1]; return o.def.toValue (o.base); }
        void play (int n, float gain = 1) { a = b = 0; const int lat = p->rack.getLatency(); for (int k = 0; k < n; ++k) { AudioBuffer<float> x (4, 512); x.clear(); auto src = [&] (int64 i, int c) { return i < 0 ? 0.0f : gain * (c ? in.r : in.l)[(size_t) (i % in.size())]; }; for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) x.setSample (c, i, src (at + i, c)); MidiBuffer m; const double t0 = Time::getMillisecondCounterHiRes(); countAllocs = true; p->processBlock (x, m); countAllocs = false; blockMs += Time::getMillisecondCounterHiRes() - t0; ++blocks; for (int i = 0; i < 512; ++i) for (int c = 0; c < 2; ++c) { const float u = q[c].tick (s[c].tick (src (at + i - lat, c))), v = q[2 + c].tick (s[2 + c].tick (x.getSample (c, i))); a += u * u; b += v * v; } h.advance (512); at += 512; if (k % 8 == 0) pump (1); } }
        bool wait (float gain = 1) { const int was = p->rack.matchNote.serial; const auto t0 = at; for (int k = 0; k < 60 && p->rack.matchNote.serial == was; ++k) { play (8, gain); pump (12); } took = (double) (at - t0) / 48000; return p->rack.matchNote.serial != was; } double took = 0;
        double gap() const { return 10 * std::log10 (b / a); }
    };
    struct Case { const char* name; std::function<void (Rig&)> build; }; const Case cases[] {
        { "+9 dB", [] (Rig& r) { r.add (0, "gain", { { "gain", 9 } }); } }, { "-12 dB", [] (Rig& r) { r.add (0, "gain", { { "gain", -12 } }); } }, { "alcak geciren filtre", [] (Rig& r) { r.add (0, "filter", { { "type", 0 }, { "cut", 500 } }); } }, { "Drive", [] (Rig& r) { r.add (0, "dist", { { "drive", 18 } }); } },
        { "gecikmeli yol (Poly Pitch + Linear Pro EQ)", [] (Rig& r) { r.add (0, "pitch", { { "semi", 5 } }); r.add (1, "proeq", { { "phase", 2 } }); r.add (2, "gain", { { "gain", 6 } }); } }, { "Reverb %50", [] (Rig& r) { r.add (0, "reverb", { { "mix", 0.5f } }); r.add (1, "gain", { { "gain", 5 } }); } } };
    {   // A reverb tail moves: Match hears a second of it, the check four. Started at different moments the error must scatter around zero, with both engines
        for (int e = 0; e < 2; ++e) { String row; double sum = 0, most = 0; for (int from : { 0, 60, 130, 210, 300 }) { Rig r; r.add (0, "reverb", { { "mix", 0.5f }, { "v27", (float) e } }); r.add (1, "gain", { { "gain", 5 } }); r.ready(); r.play (120 + from); r.p->rack.startMatch(); r.wait(); r.play (60); r.play (375); const double g = r.gap(); row << String (g, 2) << " "; sum += g / 5; most = jmax (most, std::abs (g)); } say ("Reverb " + String (e ? "2.7" : "2.6") + ", Match started at five moments, error in dB: " + row); check (std::abs (sum) < 0.35 && most < 1.2, "no bias " + String (sum, 2)); }
    }
    for (auto& c : cases)
    {
        Rig r; c.build (r); r.ready(); auto* host = hp (*r.p, "out"); GestureLog log; host->addListener (&log); r.play (120); r.play (280); const double before = r.gap(); r.p->rack.startMatch(); check (r.p->rack.isMatching(), "olcum basladi"); const bool ok = r.wait(); check (ok && r.p->rack.matchNote.ok, String (c.name) + ": sonuc geldi"); r.play (60); r.play (375); const double after = r.gap();
        say (String (c.name) + ": fark " + String (before, 2) + " dB -> " + String (after, 2) + " dB, Output " + String (r.out(), 2) + " dB, " + String (r.took, 2) + " s dinledi"); check (std::abs (after) < (String (c.name).startsWith ("Reverb") ? 0.9 : 0.3), String (c.name) + " esitlendi " + String (after, 2)); check (r.took < 2.6, "sure " + String (r.took, 2)); check (log.begins == 1 && log.ends == 1 && log.values >= 1, "FL'e tek hareket olarak bildirildi " + String (log.begins) + "/" + String (log.values)); check (std::abs (host->getValue() - r.p->rack.master->params[1]->base.load()) < 1.0e-4f, "FL'deki deger ayni");
        check (r.p->rack.canUndo(), "geri alinir"); r.p->rack.undo(); check (std::abs (r.out()) < 1.0e-3f && ! r.p->rack.canUndo(), "tek Ctrl+Z eski Output'a doner: " + String (r.out(), 3)); check (allocs == 0, "bellek ayirma yok"); host->removeListener (&log);
    }
    {   // Added on top of an Output that is already set; almost no change on the second press
        Rig r; r.add (0, "gain", { { "gain", 4 } }); r.p->rack.master->params[1]->setValue (3); r.ready(); r.play (100); r.p->rack.startMatch(); r.wait(); const float one = r.out(); r.play (60); r.p->rack.startMatch(); r.wait(); check (std::abs (one + 4) < 0.3f && std::abs (r.out() - one) < 0.2f, "ikinci basis yerinde: " + String (one, 2) + " -> " + String (r.out(), 2));
        // Out of range: Output at +12 at most
        r.p->rack.lane (0).modules[0]->find ("gain")->setValue (-24); r.p->rack.commit(); r.play (60); r.p->rack.startMatch(); r.wait(); check (std::abs (r.out() - 12) < 0.01f && r.p->rack.matchNote.limited, "tavana dayanir ve bunu soyler");
    }
    {   // No sound, too quiet, stopped engine, cancelled, turned by hand while measuring: none of them touches Output or leaves an undo step
        Rig r; r.add (0, "gain", { { "gain", 9 } }); r.ready(); r.play (40, 0); r.p->rack.startMatch(); check (r.wait (0) && ! r.p->rack.matchNote.ok, "sessizlikte 'No signal'"); r.p->rack.startMatch(); check (r.wait (0.001f) && ! r.p->rack.matchNote.ok, "-55 dBFS altinda 'No signal'"); r.play (40); r.p->rack.startMatch(); r.play (10); r.p->rack.cancelMatch(); r.play (300); pump (150); check (! r.p->rack.isMatching(), "iptal");
        check (exactlyEqual (r.out(), 0.0f) && ! r.p->rack.canUndo(), "Output'a dokunulmadi"); const int was = r.p->rack.matchNote.serial; r.p->rack.startMatch(); pump (4300); check (r.p->rack.matchNote.serial == was + 1 && ! r.p->rack.matchNote.ok && ! r.p->rack.isMatching(), "FL durmusken kendiliginden vazgecer"); r.p->rack.startMatch(); r.play (10); r.p->rack.master->params[1]->setValue (-5); r.play (300); pump (150); check (std::abs (r.out() + 5) < 0.01f && ! r.p->rack.isMatching(), "elle cevrilen Output gecerli");
    }
    {   // Stopping playback in the middle of a measurement does not add the tail to it
        Rig r; r.add (0, "reverb", { { "mix", 0.6f }, { "decay", 8 } }); r.ready(); r.play (280); r.p->rack.startMatch(); r.wait(); const float whole = r.out(); r.p->rack.undo(); r.play (200); r.p->rack.startMatch(); r.play (50); r.wait (0); say ("Reverb: kesintisiz olcum " + String (whole, 2) + " dB, ortasinda durdurulan " + String (r.out(), 2) + " dB"); check (std::abs (r.out() - whole) < 3, "yarida kesilen olcum makul");
    }
    {   // Cost of listening
        Rig r; r.ready(); r.play (100); r.blockMs = 0; r.blocks = 0; r.play (300); const double off = r.blockMs / r.blocks; double on = 0; { r.p->rack.startMatch(); r.blockMs = 0; r.blocks = 0; r.play (60); on = r.blockMs / r.blocks; } say ("bos rack'in blok suresi: kapali " + String (off * 1000, 1) + " us, dinlerken " + String (on * 1000, 1) + " us (512 ornek = 10667 us)"); check (on * 1000 < 200, "dinleme hafif");
    }
}
