// v2.0 phase 2 measurements: Pro EQ, linear phase crossover, Time Shaper, master protection, Auto Gain
#include "ProEq.h"
#include "TimeShaper.h"
#include "Bench.h"

namespace
{
// Independent true-peak measurement: 16x, 128-tap sinc
float truePeak (const std::vector<float>& x, int from, int to)
{
    static std::vector<std::array<double, 128>> t; if (t.empty()) { auto bes = [] (double v) { double s = 1, q = 1; for (int i = 1; i < 50; ++i) { q *= (v / (2.0 * i)) * (v / (2.0 * i)); s += q; } return s; }; for (int p = 1; p < 16; ++p) { std::array<double, 128> h; for (int k = 0; k < 128; ++k) { const double d = k - 63 - p / 16.0, u = d / 64; h[(size_t) k] = std::sin (MathConstants<double>::pi * d) / (MathConstants<double>::pi * d) * bes (9 * std::sqrt (jmax (0.0, 1 - u * u))) / bes (9); } t.push_back (h); } }
    double m = 0; for (int i = jmax (64, from); i < jmin ((int) x.size() - 65, to); ++i) { m = jmax (m, (double) std::abs (x[(size_t) i])); if (std::abs (x[(size_t) i]) < 0.35 && std::abs (x[(size_t) i + 1]) < 0.35) continue; for (auto& h : t) { double y = 0; for (int k = 0; k < 128; ++k) y += x[(size_t) (i - 63 + k)] * h[(size_t) k]; m = jmax (m, std::abs (y)); } } return (float) m;
}
}

//============================================================================== Pro EQ
void proEq()
{
    // 1) Curve near Nyquist: analogue prototype, Natural Phase and Zero Latency (the same bilinear transform as RBJ)
    for (double sr : { 44100.0, 48000.0 })
    {
        float err[2] {}; double at[2] {}; const double hz[] { 6000, 9000, 12000, 15000, 18000, 20000, 21500 }; std::cout << "18 kHz +12 dB Bell, " << sr << " Hz, dB (analog / natural / zero):"; std::vector<double> a, g[2]; for (double f : hz) a.push_back (dB (eq::analog ({ eq::bell, 18000, 12, 1, 1 }, f)));
        for (int mode : { 0, 1 }) { One e ("proeq", sr); e.set ("phase", (float) (mode == 0 ? ProEq::natural : ProEq::zeroLatency)); e.band (1, eq::bell, 18000, 12, 1); e.sync(); check (e.lat() == 0, "zero/natural gecikmesiz"); const auto o = e.go (impulse (12000, 4800)); const std::vector<float> h (o.l.begin() + 4800, o.l.end()); for (size_t i = 0; i < 7; ++i) { g[mode].push_back (dB (response (h, hz[i], sr, 0.25))); if (const auto d = (float) std::abs (g[mode][i] - a[i]); d > err[mode]) { err[mode] = d; at[mode] = hz[i]; } } }
        for (size_t i = 0; i < 7; ++i) std::cout << "  " << hz[i] / 1000 << "k " << String (a[i], 1) << "/" << String (g[0][i], 1) << "/" << String (g[1][i], 1); std::cout << "  | en buyuk hata natural " << String (err[0], 2) << " @" << at[0] << ", zero " << String (err[1], 2) << " @" << at[1] << std::endl;
        check (err[0] < 1.6f && err[1] > 5.0f, "Natural Phase analog egriyi izliyor, bilinear daraliyor " + String (err[0], 2) + " / " + String (err[1], 2));
    }
    // 2) Linear Phase: symmetric impulse response, peak exactly at the reported latency, magnitude on the analogue curve
    for (double sr : { 44100.0, 48000.0, 96000.0 }) for (int res : { 0, 1, 2 })
    {
        One e ("proeq", sr); e.set ("res", (float) res); e.set ("phase", ProEq::linear); e.band (1, eq::bell, 400, 9, 1.2f); e.band (2, eq::highShelf, 6000, -8, 1); e.band (3, eq::lowCut, 120, 0, 1, 1); e.band (4, eq::bell, 3000, -6, 3); e.sync(); const int L = e.lat(), at = 6000; const auto o = e.go (impulse (at + 2 * L + 4000, at));
        int top = 0; for (int i = 0; i < o.size(); ++i) if (std::abs (o.l[(size_t) i]) > std::abs (o.l[(size_t) top])) top = i; float asym = 0; for (int k = 1; k < L; ++k) asym = jmax (asym, std::abs (o.l[(size_t) (at + L - k)] - o.l[(size_t) (at + L + k)])); asym /= std::abs (o.l[(size_t) top]);
        const std::vector<float> h (o.l.begin() + at, o.l.end()); float worst = 0; double w0 = 0; for (double f : { 60., 90., 150., 250., 400., 700., 1500., 3000., 5000., 8000., 14000., 19000. }) { double a = 1; for (auto& s : { eq::Spec { eq::bell, 400, 9, 1.2f, 1 }, eq::Spec { eq::highShelf, 6000, -8, 1, 1 }, eq::Spec { eq::lowCut, 120, 0, 1, 1 }, eq::Spec { eq::bell, 3000, -6, 3, 1 } }) a *= eq::analog (s, f); if (const float d = std::abs (dB (response (h, f, sr, 0.25)) - dB (a)); d > worst) { worst = d; w0 = f; } }
        std::cout << "linear " << sr << " Hz, " << (res == 0 ? "Low" : res == 1 ? "Medium" : "High") << ": PDC " << L << ", tepe " << top - at << ", simetri hatasi " << String (dB (asym), 1) << " dB, analogdan sapma " << String (worst, 2) << " dB @" << w0 << std::endl;
        check (L > 0 && top - at == L && asym < 1.0e-4f, "linear durtu simetrik ve PDC tam " + String (sr) + "/" + String (res));         float mid = 0; for (double f : { 250., 400., 700., 1500., 3000., 5000., 8000., 14000., 19000. }) { double a = 1; for (auto& s : { eq::Spec { eq::bell, 400, 9, 1.2f, 1 }, eq::Spec { eq::highShelf, 6000, -8, 1, 1 }, eq::Spec { eq::lowCut, 120, 0, 1, 1 }, eq::Spec { eq::bell, 3000, -6, 3, 1 } }) a *= eq::analog (s, f); mid = jmax (mid, std::abs (dB (response (h, f, sr, 0.25)) - dB (a))); } check (mid < 0.25f && worst < (res == 0 ? 4.0f : res == 1 ? 1.2f : 0.4f), "linear genlik " + String (mid, 2) + " / " + String (worst, 2));
    }
    // 3) Neutral bands do not change the sound
    for (int mode : { 0, 1, 2 }) { One e ("proeq"); e.set ("phase", (float) mode); e.band (1, eq::bell, 1000, 0, 1); e.band (2, eq::highShelf, 5000, 0, 1); e.sync(); const auto in = testSignal (48000), o = e.go (in); One t (nullptr); Sig ref = in; if (mode != 2) { One g ("gain"); ref = g.go (in); } const float d = diff (ref, o, 12000, e.lat()); check (d < 2.0e-5f, "notr Pro EQ, mod " + String (mode) + ": " + String (d, 7)); }

    // 4) Channel modes: the L -> L and L -> R paths are the same matrix in all three modes
    for (int chan = 0; chan < 5; ++chan)
    {
        double want[2]; const double g = std::pow (10.0, 9 / 20.0); switch (chan) { case 0: want[0] = g; want[1] = 0; break; case 1: want[0] = (g + 1) / 2; want[1] = (g - 1) / 2; break; case 2: want[0] = (g + 1) / 2; want[1] = (g - 1) / 2; break; case 3: want[0] = g; want[1] = 0; break; default: want[0] = 1; want[1] = 0; }
        for (int mode : { 0, 1, 2 }) { One e ("proeq"); e.set ("phase", (float) mode); e.band (1, eq::bell, 1000, 9, 1, 1, chan); e.sync(); const auto o = e.go (impulse (6000 + 2 * e.lat() + 6000, 6000, 0.25f, 0)); const double a = response (std::vector<float> (o.l.begin() + 6000, o.l.end()), 1000, 48000, 0.25), b = response (std::vector<float> (o.r.begin() + 6000, o.r.end()), 1000, 48000, 0.25); check (std::abs (a - want[0]) < 0.03 && std::abs (b - want[1]) < 0.03, "kanal " + String (chan) + " mod " + String (mode) + ": " + String (a, 3) + " " + String (b, 3) + " beklenen " + String (want[0], 3) + " " + String (want[1], 3)); }
    }
    // 5) Dynamic EQ: above the threshold the gain falls (or rises), below it the sound is untouched
    for (int mode : { 0, 1, 2 }) for (float range : { -12.0f, 9.0f })
    {
        One e ("proeq"); e.set ("phase", (float) mode); e.band (1, eq::bell, 1000, 0, 1); e.set ("b1_dyn", 1); e.set ("b1_thr", -30); e.set ("b1_range", range); e.sync(); auto lvl = [&] (float a) { const auto o = e.go (sine (1000, 48000, a)); return dB (mag (o, 1000, 28000) / a); }; const float loud = lvl (0.5f), mid = lvl (0.0562f), quiet = lvl (0.003f);
        std::cout << "dynamic mod " << mode << ", range " << range << " dB, esik -30: giris -6 dBFS " << String (loud, 2) << " dB, -25 dBFS " << String (mid, 2) << " dB, -50 dBFS " << String (quiet, 2) << " dB" << std::endl; check (std::abs (loud - range) < 0.4f && std::abs (quiet) < 0.05f && std::abs (mid) > 1 && std::abs (mid) < std::abs (range), "dynamic mod " + String (mode));
        auto* q = dynamic_cast<ProEq*> (e.m.get()); e.go (sine (1000, 24000, 0.5f)); check (std::abs (q->dynUi[0].load() - range) < 0.5f, "arayuz canli kazanci goruyor " + String (q->dynUi[0].load(), 2));
    }
    // 6) Solo: only the band's region
    { One e ("proeq"); e.band (1, eq::bell, 1000, 6, 2); e.sync(); auto* q = dynamic_cast<ProEq*> (e.m.get()); q->solo = 0; const float in = dB (mag (e.go (sine (1000, 48000)), 1000, 20000) / 0.5), away = dB (mag (e.go (sine (8000, 48000)), 8000, 20000) / 0.5); check (std::abs (in - 6) < 0.5f && away < -20, "solo band " + String (in, 1) + " / " + String (away, 1)); q->solo = -1; check (std::abs (dB (mag (e.go (sine (8000, 48000)), 8000, 20000) / 0.5)) < 0.2f, "solo kapaninca temiz"); }

    // 7) Transitions while a sine plays: mode, type, adding/deleting bands. The sharpest kink must not grow much beyond the sine's own
    {
        One e ("proeq"); e.p->rack.onLatencyChanged = nullptr; e.band (1, eq::bell, 300, 6, 1); e.sync(); const int N = 512; Host h; e.p->setPlayHead (&h); std::vector<float> out; int64 pos = 0; auto feed = [&] (int blocks) { for (int b = 0; b < blocks; ++b) { AudioBuffer<float> buf (2, N); for (int i = 0; i < N; ++i, ++pos) for (int c = 0; c < 2; ++c) buf.setSample (c, i, 0.4f * (float) std::sin (tau * 220 * (double) pos / 48000)); MidiBuffer m; allocs = 0; countAllocs = true; e.p->processBlock (buf, m); countAllocs = false; check (allocs == 0, "ses thread'inde bellek ayrildi"); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + N); h.advance (N); } };
        auto worst = [&] { float m = 0, pk = 0; for (size_t i = 2; i < out.size(); ++i) { m = jmax (m, std::abs (out[i] - 2 * out[i - 1] + out[i - 2])); pk = jmax (pk, std::abs (out[i])); if (! finiteBits (out[i])) return 9.0f; } out.clear(); return pk > 2 ? 8.0f : m; };
        feed (40); worst(); feed (20); const float base = worst(); struct Step { const char* name; std::function<void()> f; };
        for (auto& s : std::vector<Step> { { "Linear", [&] { e.set ("phase", 2); e.sync(); } }, { "bant ekle (linear)", [&] { e.band (2, eq::highShelf, 2000, -9, 1); } }, { "Dynamic (linear)", [&] { e.set ("b1_dyn", 1); } }, { "High", [&] { e.set ("res", 2); e.sync(); } }, { "Mid kanal (linear)", [&] { e.set ("b1_chan", 1); } }, { "Natural", [&] { e.set ("phase", 1); e.sync(); } }, { "Zero", [&] { e.set ("phase", 0); } }, { "tip Notch", [&] { e.set ("b1_type", eq::notch); } }, { "Low Cut 48", [&] { e.set ("b1_type", eq::lowCut); e.set ("b1_slope", 2); } }, { "bant sil", [&] { e.set ("b1_on", 0); } }, { "bant ekle", [&] { e.band (3, eq::bell, 220, 12, 4); } }, { "freq sicramasi", [&] { e.set ("b3_freq", 900); } }, { "solo", [&] { dynamic_cast<ProEq*> (e.m.get())->solo = 2; } }, { "solo kapat", [&] { dynamic_cast<ProEq*> (e.m.get())->solo = -1; } } })
        { s.f(); feed (60); const float k = worst(); std::cout << "  gecis " << s.name << ": kirilma " << String (k / base, 1) << "x" << std::endl; check (k < base * 6, String ("klik: ") + s.name + " " + String (k / base, 1) + "x"); }
        e.p->setPlayHead (nullptr);
    }
    // 8) CPU load
    // DC: no DC blocker runs after Linear Phase. DC from the effect before it and from asymmetric clipping must still not remain
    { auto mean = [] (const Sig& s) { double m = 0; for (int i = s.size() - 48000; i < s.size(); ++i) m += s.l[(size_t) i]; return (float) std::abs (m / 48000); }; auto p = make(); p->rack.addInternal (0, -1, "ring")->find ("freq")->setValue (440); auto q = p->rack.addInternal (0, -1, "proeq"); q->find ("phase")->setValue (2); q->find ("b1_on")->setBase (1); p->rack.changed(); const float ring = mean (run (*p, sine (440, 48000 * 4, 0.5f), { 512 }));
      One e ("proeq"); e.set ("phase", 2); e.band (1, eq::bell, 200, 24, 1); e.sync(); Sig in (48000 * 4); for (int i = 0; i < in.size(); ++i) { const double w = MathConstants<double>::twoPi * 100 * i / 48000; in.l[(size_t) i] = in.r[(size_t) i] = (float) (0.4 * (std::sin (w) + 0.5 * std::cos (2 * w))); } const auto o = e.go (in); std::cout << "Linear Phase, DC: halka modulatoru ardinda " << String (ring, 5) << ", +24 dB asimetrik kirpmada " << String (mean (o), 5) << " (tepe " << String (peak (o), 2) << ")" << std::endl; check (ring < 1.0e-3f, "onceki efektin DC'si temizleniyor"); check (mean (o) < 3.0e-3f && peak (o) > 2.2f, "kirpma DC birakmiyor"); }
    for (int mode : { 0, 1, 2 }) for (bool dyn : { false, true }) { One e ("proeq"); e.set ("phase", (float) mode); for (int b = 1; b <= 12; ++b) { e.band (b, b == 1 ? (int) eq::lowCut : b == 12 ? (int) eq::highCut : b % 4 == 0 ? (int) eq::highShelf : (int) eq::bell, 40.0f * std::pow (1.7f, (float) b), b % 2 ? 4.0f : -4.0f, 1); if (dyn) e.set ("b" + String (b) + "_dyn", 1); } e.sync(); const auto in = testSignal (48000 * 4); double t = 0; run (*e.p, in, { 512 }); run (*e.p, in, { 512 }, false, &t); std::cout << "CPU 12 bant" << (dyn ? " + dynamic" : "") << ", mod " << mode << ": %" << String (t / 4 * 100, 2) << std::endl; timing (t / 4 < 0.05, "Pro EQ CPU"); }
}

//============================================================================== Lin Phase crossover
void linSplit()
{
    for (int bands : { 3, 4 }) for (double sr : { 48000.0, 96000.0 })
    {
        One e (nullptr, sr); e.p->rack.setBands (bands); check (e.p->rack.getLatency() == 0, "Min Phase gecikmesiz"); e.p->rack.setLinearSplit (true); e.sync(); const int L = e.lat(); const auto in = impulse (4000 + 2 * L + 6000, 4000), o = e.go (in); const float d = diff (in, o, 0, L); float worst = 0; const std::vector<float> h (o.l.begin() + 4000 + L - 2000, o.l.end()); for (int i = 0; i <= 60; ++i) worst = jmax (worst, std::abs (dB (response (h, 20 * std::pow (1000.0, i / 60.0), sr, 0.25))));
        std::cout << bands << " bant Lin Phase, " << sr << " Hz: PDC " << L << " sample (" << String (L / sr * 1000, 1) << " ms), toplamin duzlukten sapmasi " << String (worst, 4) << " dB, gecikmis girisle fark " << d << std::endl; check (L > 0 && worst < 0.1f && d < 1.0e-5f, "Lin Phase toplam duz ve PDC tam");
        // Band by band: with solo the magnitude is on the LR4 curve and the impulse is symmetric
        for (int b = 0; b < bands; ++b)
        {
            e.p->rack.lane (b).solo = true; const auto s = e.go (impulse (6000 + 2 * L + 6000, 6000)); float asym = 0; for (int k = 1; k < L; ++k) asym = jmax (asym, std::abs (s.l[(size_t) (6000 + L - k)] - s.l[(size_t) (6000 + L + k)])); check (asym < 1.0e-5f, "bant " + String (b + 1) + " durtusu simetrik " + String (asym, 7)); e.p->rack.lane (b).solo = false; e.go (Sig (4000));
        }
    }
    // While the frequency is dragged and with effects; Min <-> Lin switch
    One e (nullptr); e.p->rack.setBands (4); e.p->rack.setLinearSplit (true); e.sync(); { const int L = e.lat(); Host h; e.p->setPlayHead (&h); std::vector<float> in, out; Random rnd (3); for (int b = 0; b < 200; ++b) { if (b > 40 && b < 160) { e.p->rack.split->params[0]->setValue (80.0f + (float) b * 2); e.p->rack.split->params[1]->setValue (900.0f + (float) (b % 13) * 90); } AudioBuffer<float> buf (2, 512); for (int i = 0; i < 512; ++i) { const float x = rnd.nextFloat() - 0.5f; in.push_back (x); buf.setSample (0, i, x); buf.setSample (1, i, x); } MidiBuffer m; allocs = 0; countAllocs = true; e.p->processBlock (buf, m); countAllocs = false; check (allocs == 0, "ses thread'inde bellek"); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); h.advance (512); } float d = 0; for (size_t i = 10000; i + (size_t) L < out.size(); ++i) d = jmax (d, std::abs (in[i] - out[i + (size_t) L])); check (d < 1.0e-5f, "frekans suruklenirken toplam bozulmadi " + String (d, 7)); e.p->setPlayHead (nullptr); }
    { const auto li = e.p->rack.addInternal (1, -1, "limit"); li->find ("ceil")->setValue (0); e.sync(); e.go (Sig (24000)); const auto in = impulse (20000, 6000), o = e.go (in); int top = 0; for (int i = 0; i < o.size(); ++i) if (std::abs (o.l[(size_t) i]) > std::abs (o.l[(size_t) top])) top = i; check (top == 6000 + e.lat(), "bantta gecikmeli efekt varken PDC tam " + String (top - 6000) + " / " + String (e.lat())); e.p->rack.removeModule (li->id); e.sync(); }
    {
        const auto s = sine (220, 48000 * 3, 0.4f); Host h; e.p->setPlayHead (&h); std::vector<float> out; for (int o = 0, b = 0; o + 512 <= s.size(); o += 512, ++b) { if (b == 60) { e.p->rack.setLinearSplit (false); } if (b == 120) e.p->rack.setLinearSplit (true); if (b == 180) e.p->rack.setBands (3); AudioBuffer<float> buf (2, 512); for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, s.l.data() + o, 512); MidiBuffer m; e.p->processBlock (buf, m); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); h.advance (512); }
        float m = 0, base = 0; for (size_t i = 12000; i < out.size(); ++i) { const float k = std::abs (out[i] - 2 * out[i - 1] + out[i - 2]); m = jmax (m, k); if (i < 24000) base = jmax (base, k); } std::cout << "Min <-> Lin gecisi: kirilma " << String (m / base, 2) << "x" << std::endl; check (m < base * 6, "Min/Lin gecisi temiz " + String (m / base, 1)); e.p->setPlayHead (nullptr);
    }
    { ValueTree t = e.p->rack.toTree (false); check ((bool) t["linSplit"], "Lin Phase kaydediliyor"); One f (nullptr); check (! f.p->rack.toTree (false).hasProperty ("linSplit"), "varsayilan kayitta iz yok"); f.p->rack.fromTree (t); check (f.p->rack.linearSplit(), "Lin Phase yukleniyor"); }
    { One f (nullptr); f.p->rack.setBands (4); f.p->rack.setLinearSplit (true); f.sync(); const auto in = testSignal (48000 * 4); double t = 0; run (*f.p, in, { 512 }, false, &t); std::cout << "CPU 4 bant Lin Phase: %" << String (t / 4 * 100, 2) << std::endl; timing (t / 4 < 0.03, "Lin Phase CPU"); }
}

//============================================================================== Time Shaper
void timeShaper()
{
    const int count = (int) TimeShaper::patterns (0).size() + (int) TimeShaper::patterns (1).size() - 2; std::cout << TimeShaper::patterns (0).size() - 1 << " Time + " << TimeShaper::patterns (1).size() - 1 << " Volume pattern" << std::endl; check (count >= 36, "en az 36 pattern");
    auto index = [] (int w, const char* n) { auto& v = TimeShaper::patterns (w); for (size_t i = 0; i < v.size(); ++i) if (String (v[i].name) == n) return (float) i; return -1.0f; }; hostBpm = 120;      // 1 bar = 96000 samples
    { One t ("tshape"); const auto in = testSignal (48000); One g ("gain"); const auto ref = g.go (in), o = t.go (in); check (t.lat() == 40 && diff (ref, o, 0, 40) < 1.0e-6f, "notr Time Shaper " + String (diff (ref, o, 0, 40), 7)); }

    // Half-Speed: 440 Hz in -> 220 Hz out (-12 semitones)
    for (auto* n : { "Half-Speed 1/2 Bar", "Half-Speed 1 Bar", "Half-Speed 2 Bar" })
    {
        One t ("tshape"); t.set ("tpat", index (0, n)); const auto o = t.go (sine (440, 48000 * 6)); double best = 0, at = 0; Sig cut (30000); const int from = 192000 + 6000; std::copy (o.l.begin() + from, o.l.begin() + from + 30000, cut.l.begin()); for (double f = 200; f < 480; f += 0.25) if (const double a = mag (cut, f, 0); a > best) { best = a; at = f; }
        const float left = dB (mag (cut, 440, 0) / best); std::cout << n << ": 440 Hz -> " << at << " Hz (" << String (12 * std::log2 (at / 440), 2) << " yarim ses), kalan 440 Hz " << String (left, 1) << " dB, seviye " << String (dB (best / 0.5), 2) << " dB" << std::endl; check (std::abs (at - 220) < 0.6 && left < -60 && std::abs (dB (best / 0.5)) < 0.2f, String (n) + " yari frekans");
    }
    // Reverse: the output is the previous slice backwards, sample by sample
    { One t ("tshape"); t.set ("tpat", index (0, "1/2 Bar Reverse")); Sig in (192000); Random r (5); for (int i = 0; i < in.size(); ++i) in.l[(size_t) i] = in.r[(size_t) i] = r.nextFloat() - 0.5f; const auto o = t.go (in); float d = 0; for (int i = 1000; i < 47000; ++i) d = jmax (d, std::abs ((o.l[(size_t) (96000 + 40 + i)] - o.l[(size_t) (96000 + 39 + i)]) - (in.l[(size_t) (96000 - i)] - in.l[(size_t) (96001 - i)]))); std::cout << "Reverse: girisin ters cevrilmis haliyle fark " << String (dB (d / 0.5f), 1) << " dB (ardisik ornek farki uzerinden)" << std::endl; check (d < 0.002f, "Reverse tam ters " + String (d, 5)); }
    // 1/16 Repeat: every slice equals the first one; the first millisecond of a hit stays intact
    { One t ("tshape"); t.set ("tpat", index (0, "1/16 Repeat")); const auto in = testSignal (192000), o = t.go (in); float d = 0; for (int k = 1; k < 8; ++k) for (int i = 0; i < 5700; ++i) d = jmax (d, std::abs (o.l[(size_t) (96000 + 40 + k * 6000 + i)] - o.l[(size_t) (96000 + 40 + i)])); check (d < 0.02f, "tekrarlar birbirinin ayni, atak dahil " + String (d, 4)); }
    // Volume: peak/dip of the pump
    { One t ("tshape"); t.set ("vpat", index (1, "4-on-the-Floor Pump")); const auto o = t.go (sine (1000, 192000)); const float lo = rms (o, 96000 + 200, 96000 + 2000), hi = rms (o, 96000 + 20000, 96000 + 23500); check (dB (hi / lo) > 20 && std::abs (dB (hi / 0.35355)) < 0.1f, "pump derinligi " + String (dB (hi / lo), 1)); t.set ("vmix", 0); const auto q = t.go (sine (1000, 96000)); check (std::abs (dB (rms (q, 48000 + 200, 48000 + 2000) / 0.35355)) < 0.05f, "Vol Mix 0 temiz"); }

    // All patterns: clicks, NaN, memory, CPU.  Criterion: the sharpest kink in a 110 Hz sine next to that of a hard cut
    const auto tone = sine (110, 48000 * 9, 0.5f), rich = testSignal (48000 * 4); float hard = 0; { Sig c = tone; for (int i = 0; i < c.size(); ++i) if ((i / 6000) % 2) c.l[(size_t) i] = c.r[(size_t) i] = -c.l[(size_t) i]; hard = kink (c, 0, c.size()); } double cpu = 0; String slowest; float worst = 0; String bad;
    for (int w = 0; w < 2; ++w) for (size_t i = 1; i < TimeShaper::patterns (w).size(); ++i)
    {
        const auto& p = TimeShaper::patterns (w)[i]; One t ("tshape"); t.set (w ? "vpat" : "tpat", (float) i); allocs = 0; const auto o = t.go (tone, 441); const float k = kink (o, 100, o.size()); if (k > worst) { worst = k; bad = p.name; } double sec = 0; const auto q = run (*t.p, rich, { 512 }, false, &sec); if (sec / 4 > cpu) { cpu = sec / 4; slowest = p.name; }
        check (finite (o) && finite (q) && peak (o) < 0.75f && allocs == 0, String (p.name) + " temiz: tepe " + String (peak (o), 3) + " allocs " + String (allocs)); check (k < 0.06f, String ("klik: ") + p.name + " " + String (k, 4)); check (rms (o, 96000, 288000) > 0.05f, String (p.name) + " ses veriyor"); float d = 0; const auto r0 = rms (tone, 96000, 288000); d = std::abs (rms (o, 96000, 288000) - r0); ignoreUnused (d);
        for (auto& pt : p.pts) check (pt.x >= 0 && pt.x <= 1 && pt.y >= 0 && pt.y <= 1, String (p.name) + " sinirlar"); check (p.pts.size() <= Mseg::maxPoints && p.pts.front().x == 0 && p.pts.back().x == 1, String (p.name) + " nokta sayisi " + String (p.pts.size()));
    }
    std::cout << "en sert gecis: " << bad << " " << String (worst, 4) << " (kesintisiz sinus " << String (kink (tone, 0, 48000), 4) << ", crossfade'siz kesme " << String (hard, 3) << ").  CPU en fazla %" << String (cpu * 100, 2) << " (" << slowest << ")" << std::endl;

    // Changing pattern, length and drawing while playing; FL jumping back to the start
    {
        One t ("tshape"); Host h; t.p->setPlayHead (&h); std::vector<float> out; int64 pos = 0; Random r (9); auto* ts = dynamic_cast<TimeShaper*> (t.m.get());
        for (int b = 0; b < 900; ++b) { if (b % 7 == 3) t.set ("tpat", (float) r.nextInt ((int) TimeShaper::patterns (0).size())); if (b % 11 == 5) t.set ("vpat", (float) r.nextInt ((int) TimeShaper::patterns (1).size())); if (b % 37 == 0) t.set ("tlen", (float) r.nextInt (5)); if (b % 53 == 0) h.ppq = r.nextInt (16); if (b == 500) ts->makeCustom (0); if (b > 500 && b < 700 && b % 3 == 0) { auto v = ts->curve[0].get(); for (auto& p : v) p.y = r.nextFloat(); ts->curve[0].set (v); } AudioBuffer<float> buf (2, 256); for (int i = 0; i < 256; ++i, ++pos) for (int c = 0; c < 2; ++c) buf.setSample (c, i, 0.5f * (float) std::sin (tau * 110 * (double) pos / 48000)); MidiBuffer m; allocs = 0; countAllocs = true; t.p->processBlock (buf, m); countAllocs = false; check (allocs == 0, "bellek"); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 256); h.advance (256); }
        float k = 0; bool ok = true; for (size_t i = 2; i < out.size(); ++i) { ok &= finiteBits (out[i]); k = jmax (k, std::abs (out[i] - 2 * out[i - 1] + out[i - 2])); } std::cout << "calarken degisim: kirilma " << String (k, 4) << std::endl; check (ok && k < 0.12f, "calarken degisim temiz " + String (k, 4)); t.p->setPlayHead (nullptr);
    }
    // Saving
    { One a ("tshape"); auto* x = dynamic_cast<TimeShaper*> (a.m.get()); a.set ("tpat", 5); x->makeCustom (0); check (x->custom (0) && x->curve[0].get().size() == TimeShaper::patterns (0)[5].pts.size(), "pattern cizime kopyalandi"); auto v = x->curve[0].get(); v.back().y = 0.33f; x->curve[0].set (v); One b (nullptr); b.p->rack.fromTree (a.p->rack.toTree (false)); auto* y = dynamic_cast<TimeShaper*> (b.p->rack.lane (0).modules[0].get()); check (y != nullptr && y->custom (0) && y->curve[0].toText() == x->curve[0].toText() && y->native[0] == x->native[0], "cizilen egri kaydediliyor"); }
    hostBpm = 140;
}

//============================================================================== Auto Gain
void autoGain()
{
    // Independent measurement: K-weighted mean power (linear in LUFS)
    auto lufs = [] (const Sig& s, int from) { juce::dsp::IIR::Filter<double> a[2], b[2]; double e = 0; for (int c = 0; c < 2; ++c) { a[c].coefficients = new juce::dsp::IIR::Coefficients<double> (1.53512485958697, -2.69169618940638, 1.19839281085285, 1.0, -1.69065929318241, 0.73248077421585); b[c].coefficients = new juce::dsp::IIR::Coefficients<double> (1.0, -2.0, 1.0, 1.0, -1.99004745483398, 0.99007225036621); a[c].reset(); b[c].reset(); const auto& v = c ? s.r : s.l; for (int i = 0; i < s.size(); ++i) { const double y = b[c].processSample (a[c].processSample (v[(size_t) i])); if (i >= from) e += y * y; } } return -0.691 + 10 * std::log10 (jmax (1.0e-12, e / (s.size() - from))); };
    const auto drums = testSignal (48000 * 8); Sig soft = drums; for (auto* v : { &soft.l, &soft.r }) for (auto& x : *v) x *= 0.12f; const int from = 48000 * 3; const double inL = lufs (drums, from), softL = lufs (soft, from); std::cout << "giris " << String (inL, 1) << " / " << String (softL, 1) << " LUFS" << std::endl;
    struct Set { const char *type, *text; std::vector<std::pair<const char*, float>> v; const Sig* in; }; const std::vector<Set> sets {
        { "dist", "Drive Tube 12 dB", { { "drive", 12 } }, &drums }, { "dist", "Drive Hard 36 dB", { { "type", 2 }, { "drive", 36 } }, &drums }, { "dist", "Drive Fuzz 48 dB (kisik giris)", { { "type", 6 }, { "drive", 48 } }, &soft }, { "dist", "Drive Crush 24 dB", { { "type", 8 }, { "drive", 24 } }, &drums },
        { "multi", "OTT 100% (kisik giris)", { { "depth", 1 } }, &soft }, { "multi", "OTT 100%, bantlar +12", { { "depth", 1 }, { "lg", 12 }, { "mg", 12 }, { "hg", 12 } }, &drums },
        { "proeq", "Pro EQ +18 dB raf", { { "b1_on", 1 }, { "b1_type", 1 }, { "b1_freq", 400 }, { "b1_gain", 18 } }, &drums }, { "proeq", "Pro EQ dar kesim", { { "b1_on", 1 }, { "b1_type", 4 }, { "b1_freq", 700 } }, &drums } };
    for (auto& s : sets)
    {
        double level[2]; Sig last; const double ref = s.in == &soft ? softL : inL; for (int on : { 0, 1 }) { One e (s.type); for (auto& [k, v] : s.v) e.set (k, v); e.set ("ag", (float) on); last = e.go (*s.in); level[on] = lufs (last, from) - ref; check (finite (last), "gecerli ses"); }
        const float d0 = (float) std::abs (level[0]), d1 = (float) std::abs (level[1]); std::cout << s.text << ": girise gore fark  kapali " << String (level[0], 2) << " LU, Auto Gain " << String (level[1], 2) << " LU" << std::endl; check (d1 < 0.7f && (d1 < d0 * 0.35f || d0 < 1.0f), String ("Auto Gain dengeliyor: ") + s.text);
    }
    // Pumping: with steady noise and hits the gain must not move; in silence the last value is kept
    { One e ("dist"); e.set ("type", 1); e.set ("drive", 6); e.set ("ag", 1); const auto o = e.go (drums); e.set ("ag", 0); const auto p = e.go (drums); float lo = 100, hi = -100; for (int k = 4 * 48000; k + 4800 < o.size(); k += 2400) { const float d = dB (rms (o, k, k + 4800) / rms (p, k, k + 4800)); lo = jmin (lo, d); hi = jmax (hi, d); } std::cout << "vuruslar boyunca Auto Gain oynamasi: " << String (hi - lo, 2) << " dB" << std::endl; check (hi - lo < 0.5f, "pompalama yok " + String (hi - lo, 2)); }
    // Ceiling: even with an almost silent output the gain does not exceed +24 dB; a sudden drive increase does not blow up
    { AutoGain g; g.prepare (48000); float a[32], b[32], z = 0; for (int i = 0; i < 32; ++i) a[i] = (i & 1) ? 0.5f : -0.5f; for (int i = 0; i < 32; ++i) b[i] = a[i] * 0.0005f; for (int k = 0; k < 6000; ++k) z = jmax (z, g.update (a, a, b, b, 32, true)); check (z <= 15.86f && z > 15.0f, "kazanc tavani " + String (dB (z), 2)); }
    { One e ("dist"); e.set ("type", 2); e.set ("drive", 0); e.set ("ag", 1); e.go (drums); e.set ("drive", 48); const auto o = e.go (drums); auto part = [] (const Sig& s, int from, int n) { Sig r (s); r.l.assign (s.l.begin() + from, s.l.begin() + from + n); r.r.assign (s.r.begin() + from, s.r.begin() + from + n); return r; }; auto over = [&] (const Sig& s, int from, int n) { return (float) (lufs (part (s, from, n), 0) - lufs (part (drums, from, n), 0)); }; const float sudden = over (o, 0, 9600), after = over (o, 9600, 24000); One x ("dist"); x.set ("type", 2); x.set ("drive", 0); x.go (drums); x.set ("drive", 48); const auto raw = x.go (drums); const float rawOver = over (raw, 9600, 24000); std::cout << "Drive 0 -> 48 dB: girise gore ilk 200 ms " << String (sudden, 1) << " LU, sonraki 500 ms " << String (after, 1) << " LU (Auto Gain kapaliyken " << String (over (raw, 0, 9600), 1) << " / " << String (rawOver, 1) << "), tepe " << String (dB (peak (o)), 1) << " / " << String (dB (peak (raw)), 1) << " dBFS, 1 s sonra " << String (dB (peak (o, 48000)), 1) << std::endl; check (after < 4 && after < rawOver - 5 && sudden < over (raw, 0, 9600) && peak (o) < peak (raw) * 1.5f && finite (o), "ani drive artisi: 200 ms icinde toparliyor"); }
    // Identical to the old sound while off: compared in the 'compat' section
}

//============================================================================== master protection
void guardTest()
{
    auto params = [] (One& e, int mode) { e.p->rack.master->params[2]->setValue ((float) mode); e.sync(); };
    { One a (nullptr), b (nullptr); params (b, 0); const auto in = testSignal (48000); check (diff (a.go (in), in) == 0 && diff (b.go (in), in) == 0 && b.lat() == 0, "Off bit bit ayni"); check (OutputGuard::names()[0] == "Off" && a.p->rack.protection() == 0, "varsayilan Off"); }
    const float ceiling = std::pow (10.0f, -0.1f / 20.0f);
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const int n = (int) sr * 2; struct Case { const char* name; Sig s; }; std::vector<Case> cases; auto fill = [&] (const char* name, auto&& f) { Sig s (n); for (int i = 0; i < n; ++i) { s.l[(size_t) i] = f (i, 0); s.r[(size_t) i] = f (i, 1); } cases.push_back ({ name, std::move (s) }); }; Random rnd (11);
        fill ("fs/4 sinus, 45 derece (+3 dB ornekler arasi)", [&] (int i, int) { return 1.2f * (float) std::sin (MathConstants<double>::halfPi * i + MathConstants<double>::pi / 4); });
        fill ("fs/6 patlamalar", [&] (int i, int) { return ((i / 3000) % 2 ? 1.9f : 0.2f) * (float) std::sin (tau / 6 * i + 0.52); }); fill ("beyaz gurultu +9 dB", [&] (int, int) { return 2.8f * (rnd.nextFloat() * 2 - 1); }); fill ("kare dalga", [&] (int i, int c) { return ((i / (c ? 37 : 53)) % 2) ? 1.3f : -1.3f; }); fill ("tek sample durtuler", [&] (int i, int c) { return i % 997 == c ? 1.8f : i % 997 == 1 + c ? -1.8f : 0.0f; }); fill ("bas + tiz", [&] (int i, int) { return 0.9f * (float) std::sin (tau * 50 * i / sr) + 0.9f * (float) std::sin (tau * 0.41 * i); });
        for (auto& c : cases)
        {
            One e (nullptr, sr); params (e, OutputGuard::tpLimit); const float in = truePeak (c.s.l, 4000, 30000); const auto o = e.go (c.s, 512); const float tp = jmax (truePeak (o.l, 100, n / 2), truePeak (o.r, 100, n / 2)); if (sr == 48000.0) std::cout << "TP Limit | " << c.name << ": giris " << String (dB (in), 2) << " dBTP -> cikis " << String (dB (tp), 3) << " dBTP" << std::endl; check (tp <= ceiling, String ("TP tavani: ") + c.name + " " + String (sr) + " " + String (dB (tp), 3)); check (tp > 0.7f, String ("gereksiz kisma yok: ") + c.name + " " + String (dB (tp), 2));
        }
        { One e (nullptr, sr); params (e, OutputGuard::tpLimit); const auto in = impulse (20000, 9000, 0.5f, 0.5f), o = e.go (in); check (e.lat() > 0 && diff (in, o, 0, e.lat()) == 0, "tavan altinda ses birebir, PDC tam " + String (e.lat())); if (sr == 48000.0) std::cout << "TP Limit PDC " << e.lat() << " sample (" << String (e.lat() / sr * 1000, 2) << " ms)" << std::endl; }
    }
    // Distortion: a 60 Hz sine 3 dB over; the limiter must not cut the waveform
    { One e (nullptr); params (e, OutputGuard::tpLimit); const auto o = e.go (sine (60, 96000, 1.38f)); const float f = mag (o, 60, 48000), h3 = mag (o, 180, 48000); std::cout << "60 Hz, 3 dB kisma: 3. harmonik " << String (dB (h3 / f), 1) << " dB" << std::endl; check (dB (h3 / f) < -38, "bas distorsiyonu " + String (dB (h3 / f), 1)); }
    // Soft Clip
    { One e (nullptr); params (e, OutputGuard::softClip); std::cout << "Soft Clip PDC " << e.lat() << std::endl; const auto o = e.go (sine (997, 48000, 2.0f)); check (peak (o, 2000) <= 1.0f && peak (o, 2000) > 0.9f, "Soft Clip tavani " + String (peak (o, 2000), 3)); const auto q = e.go (sine (997, 48000, 0.4f)); check (std::abs (dB (mag (q, 997, 20000) / 0.4)) < 0.02f && dB (mag (q, 2991, 20000) / 0.4) < -90, "diz altinda temiz " + String (dB (mag (q, 2991, 20000) / 0.4), 1)); const auto a = e.go (sine (7000, 48000, 1.6f)); std::cout << "Soft Clip 7 kHz: katlanan 13 kHz " << String (dB (mag (a, 48000 - 35000, 20000) / mag (a, 7000, 20000)), 1) << " dB" << std::endl; check (dB (mag (a, 13000, 20000) / mag (a, 7000, 20000)) < -70, "Soft Clip aliasing"); }
    // Mode change while playing
    { One e (nullptr); Host h; e.p->setPlayHead (&h); std::vector<float> out; int64 pos = 0; for (int b = 0; b < 400; ++b) { if (b % 50 == 25) { e.p->rack.master->params[2]->setValue ((float) ((b / 50) % 3)); e.p->rack.changed(); } AudioBuffer<float> buf (2, 256); for (int i = 0; i < 256; ++i, ++pos) for (int c = 0; c < 2; ++c) buf.setSample (c, i, 0.5f * (float) std::sin (tau * 110 * (double) pos / 48000)); MidiBuffer m; allocs = 0; countAllocs = true; e.p->processBlock (buf, m); countAllocs = false; check (allocs == 0, "bellek"); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 256); h.advance (256); } float k = 0; for (size_t i = 2; i < out.size(); ++i) k = jmax (k, std::abs (out[i] - 2 * out[i - 1] + out[i - 2])); std::cout << "koruma modu calarken degisti: kirilma " << String (k, 4) << std::endl; check (k < 0.02f, "koruma gecisi temiz " + String (k, 4)); e.p->setPlayHead (nullptr); }
    { One e (nullptr); params (e, OutputGuard::tpLimit); Sig in = testSignal (48000 * 4); for (auto& x : in.l) x *= 3; double t = 0; run (*e.p, in, { 512 }, false, &t); std::cout << "CPU TP Limit: %" << String (t / 4 * 100, 2) << std::endl; timing (t / 4 < 0.03, "TP Limit CPU"); }
}
