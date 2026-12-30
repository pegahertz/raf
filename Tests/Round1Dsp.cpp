// 2.3: compressor modes, SC HPF, Transient Shaper check and latency-aligned Delta
#include "Bench.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }

// Runs a module without a rack, directly in chunks of 32: the measured gain is the effect's alone
struct Bare
{
    One o; Module& m;
    explicit Bare (const char* type, double rate = 48000) : o (type, rate), m (*o.m) {}
    void set (const char* id, float v) { m.find (id)->setValue (v); }
    void norm (const char* id, float v) { m.find (id)->setBase (v); }
    Sig go (const Sig& in, bool fresh = true)
    {
        if (fresh) m.reset(); for (auto* p : m.params) p->eff = p->base; Sig out = in; ChunkInfo ci; ci.sampleRate = o.sr; countAllocs = true;
        for (int i = 0; i < in.size(); i += kChunk) m.process (out.l.data() + i, out.r.data() + i, jmin (kChunk, in.size() - i), ci); countAllocs = false; return out;
    }
};
// A signal of constant magnitude and changing sign: gain at every sample = |output| / |input|
struct Step { double seconds; float db; };
Sig steps (const std::vector<Step>& plan, double sr = 48000) { Sig s; int k = 0; for (auto& p : plan) for (int i = 0; i < (int) (p.seconds * sr); ++i, ++k) { const float x = Decibels::decibelsToGain (p.db) * ((k / 24) % 2 == 0 ? 1.0f : -1.0f); s.l.push_back (x); s.r.push_back (x); } return s; }
std::vector<float> cut (const Sig& in, const Sig& out) { std::vector<float> g ((size_t) in.size()); for (int i = 0; i < in.size(); ++i) g[(size_t) i] = -dB (std::abs (out.l[(size_t) i]) / jmax (1.0e-9f, std::abs (in.l[(size_t) i]))); return g; }
// first moment after 'from' at which the curve crosses 'level', ms
double reach (const std::vector<float>& g, int from, float level, bool up, double sr = 48000) { for (size_t i = (size_t) from; i < g.size(); ++i) if (up ? g[i] >= level : g[i] <= level) return 1000.0 * ((int) i - from) / sr; return -1; }
}

void compressorModes()
{
    const char* const names[] { "Clean", "FET", "Opto" }; const double sr = 192000;      // fine time resolution for a microsecond attack
    double att[3] {}, half[3] {}, tail[3] {}, brief[3] {}; float deep[3] {};
    for (int m = 0; m < 3; ++m)
    {
        Bare c ("comp", sr); c.set ("mode", (float) m); c.set ("thr", -24); c.set ("ratio", 4); c.set ("knee", 6);
        // press for 3 s, let go; then a short peak of 60 ms
        const auto in = steps ({ { 0.1, -60 }, { 3, -4 }, { 6, -60 } }, sr), out = c.go (in); const auto g = cut (in, out); const int on = (int) (0.1 * sr), off = (int) (3.1 * sr); deep[m] = g[(size_t) off - 1];
        att[m] = reach (g, on, 0.632f * deep[m], true, sr); half[m] = reach (g, off, 0.5f * deep[m], false, sr); tail[m] = reach (g, off, 0.1f * deep[m], false, sr);
        const auto in2 = steps ({ { 0.1, -60 }, { 0.06, -4 }, { 4, -60 } }, sr), out2 = c.go (in2); const auto g2 = cut (in2, out2); const int off2 = (int) (0.16 * sr); const float d2 = g2[(size_t) off2 - 1]; brief[m] = reach (g2, off2, 0.1f * d2, false, sr);
        say (String (names[m]) + ": kisma " + String (deep[m], 1) + " dB, atak (%63) " + (att[m] < 1 ? String (roundToInt (att[m] * 1000)) + " us" : String (att[m], 1) + " ms") + ", birakma: ilk yari " + String (roundToInt (half[m])) + " ms, %90'i " + String (roundToInt (tail[m])) + " ms; 60 ms'lik tepeden sonra %90'i " + String (roundToInt (brief[m])) + " ms");
        const float want = m == 2 ? 17.26f : 15; check (std::abs (deep[m] - want) < 1.2f, String (names[m]) + ": 20 dB asimda 4:1 kisma, olculen " + String (deep[m], 2));      // Opto listens to RMS: a square wave is 3 dB above a sine with the same peak
        check (finite (out) && allocs == 0, "sonlu, bellek ayrilmadi");
        // The release goes one way: no bouncing back
        float worst = 0; for (int i = off + 24; i < g.size() - 1; ++i) worst = jmax (worst, g[(size_t) i + 1] - g[(size_t) i]); check (worst < 0.05f, String (names[m]) + ": birakma pruzsuz " + String (worst, 3));
    }
    check (att[1] < 0.3 && att[1] < att[0] / 15 && att[1] < att[2] / 15, "FET atagi mikrosaniyelerde"); check (att[2] > 5 && att[2] < 40, "Opto atagi yumusak");
    check (half[2] < 150 && tail[2] > 8 * half[2] && tail[2] > 600, "Opto iki asamali: yari " + String (half[2], 0) + " ms, kuyruk " + String (tail[2], 0) + " ms"); check (tail[0] / half[0] < 4.2, "Clean tek asamali");
    check (tail[1] > 1.6 * brief[1], "FET programa bagli: kisa tepeden " + String (brief[1], 0) + " ms, uzun basmadan " + String (tail[1], 0) + " ms"); check (tail[2] > 1.5 * brief[2], "Opto hafizali: uzun basmadan sonra gec toparlanir");

    // FET: the attack gets faster as the level rises (true feedback). It does not in Clean
    { double t[2][2] {}; for (int m = 0; m < 2; ++m) for (int k = 0; k < 2; ++k) { Bare c ("comp", sr); c.set ("mode", (float) m); c.set ("thr", -30); c.set ("knee", 0); if (m == 1) c.norm ("att", 1); const auto in = steps ({ { 0.05, -60 }, { 0.5, k == 0 ? -24.0f : 0.0f } }, sr); const auto g = cut (in, c.go (in)); t[m][k] = reach (g, (int) (0.05 * sr), 0.632f * g.back(), true, sr); } check (t[1][0] > 2 * t[1][1], "FET: yuksek tepe daha hizli yakalanir"); check (std::abs (t[0][0] - t[0][1]) < 0.1 * t[0][0] + 0.05, "Clean: atak seviyeden bagimsiz"); say ("atak, 6 dB ve 30 dB asimda: Clean " + String (t[0][0], 2) + " / " + String (t[0][1], 2) + " ms, FET (800 us) " + String (t[1][0] * 1000, 0) + " / " + String (t[1][1] * 1000, 0) + " us"); }

    // Static curve: Opto's wide knee starts below the threshold
    { String line; for (float over : { -8.0f, -4.0f, 0.0f, 6.0f, 12.0f, 24.0f }) { line << String (over, 0) << " dB:"; for (int m = 0; m < 3; ++m) { Bare c ("comp"); c.set ("mode", (float) m); c.set ("thr", -30); const auto in = steps ({ { 2.5, -30 + over } }); const float g = cut (in, c.go (in)).back(); line << " " << String (g, 1); if (over == -4.0f) check (m == 2 ? g > 0.4f : g < 0.2f, String (names[m]) + " esigin 4 dB altinda " + String (g, 2)); if (over == 24.0f) check (std::abs (g - (m == 2 ? 20.26f : 18)) < 1.5f, String (names[m]) + " 24 dB asimda " + String (g, 2)); } line << "  "; } say ("kisma (Clean FET Opto), esige gore " + line); }

    // SC HPF
    for (int m = 0; m < 3; ++m)
    {
        float got[2] {}, mid = 0; for (int k = 0; k < 2; ++k) { Bare c ("comp"); c.set ("mode", (float) m); if (k == 1) c.set ("hpf", 200); const auto in = sine (50, 96000, 0.5f); const auto out = c.go (in); got[k] = dB (rms (in, 72000, 96000) / rms (out, 72000, 96000)); if (k == 1) { const auto i2 = sine (2000, 96000, 0.5f); mid = dB (rms (i2, 72000, 96000) / rms (c.go (i2), 72000, 96000)); } }
        check (got[0] > 5 && std::abs (got[1]) < 0.01f, String (names[m]) + ": 50 Hz, HPF Off " + String (got[0], 2) + " dB, 200 Hz " + String (got[1], 4) + " dB"); check (mid > 5, "HPF ustundeki ses yine basilir"); say (String (names[m]) + " + SC HPF 200 Hz: 50 Hz sinus kismasi " + String (got[0], 1) + " dB -> " + String (std::abs (got[1]), 3) + " dB; 2 kHz " + String (mid, 1) + " dB");
    }

    // Stability at the most extreme settings: 20 us, 30:1, full-scale noise and square
    { Bare c ("comp", 44100); c.set ("mode", 1); c.norm ("att", 0); c.norm ("rel", 0); c.set ("ratio", 30); c.set ("thr", -60); c.set ("knee", 0); Sig n (88200); Random rnd (9); for (int i = 0; i < n.size(); ++i) n.l[(size_t) i] = n.r[(size_t) i] = 2 * rnd.nextFloat() - 1; const auto a = c.go (n); check (finite (a) && peak (a) <= 1.0f, "gurultu: tepe " + String (peak (a), 3)); const auto in = steps ({ { 0.1, -90 }, { 0.5, 0 } }, 44100); const auto g = cut (in, c.go (in)); float ripple = 0; for (size_t i = 6000; i + 1 < g.size(); ++i) ripple = jmax (ripple, std::abs (g[i + 1] - g[i])); check (ripple < 0.3f && std::abs (g.back() - 58) < 2, "FET kararli: dalgalanma " + String (ripple, 3) + " dB, kisma " + String (g.back(), 1)); }

    // Harmonics: none without reduction, a little with it
    { auto h3 = [] (float level) { Bare c ("comp"); c.set ("mode", 1); c.set ("thr", -18); c.norm ("rel", 1); const auto out = c.go (sine (1000, 96000, level)); return dB (mag (out, 3000, 48000) / mag (out, 1000, 48000)); }; const float quiet = h3 (0.05f), hot = h3 (0.9f); check (quiet < -100 && hot > -65 && hot < -34, "FET ucuncu harmonik: kismasiz " + String (quiet, 0) + " dB, kismada " + String (hot, 1) + " dB"); say ("FET ucuncu harmonik: kisma yokken " + String (quiet, 0) + " dB, 12 dB kismada " + String (hot, 1) + " dB"); }

    // A mode change does not jump; values are written and read according to the mode
    { One o ("comp"); o.set ("thr", -30); const auto in = sine (220, 48000 * 3, 0.5f); Host h; o.p->setPlayHead (&h); Sig out (in.size()); for (int i = 0; i < in.size(); i += 480) { if (i % 24000 == 12000) o.set ("mode", (float) ((i / 24000 + 1) % 3)); AudioBuffer<float> b (4, 480); b.clear(); for (int k = 0; k < 480; ++k) { b.setSample (0, k, in.l[(size_t) (i + k)]); b.setSample (1, k, in.r[(size_t) (i + k)]); } MidiBuffer mb; o.p->processBlock (b, mb); for (int k = 0; k < 480; ++k) { out.l[(size_t) (i + k)] = b.getSample (0, k); out.r[(size_t) (i + k)] = b.getSample (1, k); } } o.p->setPlayHead (nullptr); const float k = kink (out, 9600, out.size()); check (k < 0.012f, "mod degisimi klik yapmiyor: " + String (k, 4)); }
    { Bare c ("comp"); auto* a = c.m.find ("att"); auto* r = c.m.find ("rel"); auto* f = c.m.find ("hpf"); check (a->def.text (a->base) == "8.00 ms" && r->def.text (r->base) == "120 ms" && f->def.text (f->base) == "Off", "varsayilan yazilar: " + a->def.text (a->base) + " " + r->def.text (r->base) + " " + f->def.text (f->base)); c.set ("mode", 1); const auto t = a->def.text (a->base); check (t.endsWith (tr (" \xc2\xb5s")), "FET atagi mikrosaniye: " + t);
      auto back = [] (Param* p, const String& s) { const auto v = p->def.read (s); return v ? p->def.text (*v) : String ("?"); }; check (back (a, "50 us") == tr ("50 \xc2\xb5s") && back (a, "300") == tr ("300 \xc2\xb5s") && back (a, "0.1 ms") == tr ("100 \xc2\xb5s") && back (a, t) == t, "FET atagi yazilabilir"); c.set ("mode", 2); check (back (r, "2 s") == "2.00 s" && back (a, "10 ms") == "10 ms", "Opto degerleri yazilabilir: " + back (r, "2 s") + " " + back (a, "10 ms")); check (back (f, "off") == "Off" && back (f, "150") == "150 Hz" && back (f, "150 hz") == "150 Hz" && back (f, "5") == "Off", "SC HPF yazilabilir"); }
    // CPU
    { String line; const auto in = testSignal (48000 * 10); for (int m = 0; m < 3; ++m) { double best = 1.0e9; for (int k = 0; k < 3; ++k) { One o ("comp"); o.set ("mode", (float) m); o.set ("thr", -30); double t = 0; run (*o.p, in, { 256 }, false, &t); best = jmin (best, t); } line << names[m] << " %" << String (best * 10, 2) << "  "; check (best * 10 < 1.5, "yuk"); } say ("islemci (bir cekirdek, rack dahil): " + line); }
}

void transientAudit()
{
    // The same drum hit at -24 and -3 dBFS: the gain curves must coincide
    auto drum = [] (float peakDb) { Sig s (48000); Random r (5); float top = 0; double ph = 0; for (int i = 0; i < 48000; ++i) { const int k = i % 24000 - 2400; if (k < 0) continue; const double x = k / 48000.0; ph += (50 + 150 * std::exp (-x / 0.02)) / 48000; const float v = (float) (std::sin (tau * ph) * std::exp (-x / 0.12) + 0.5 * (2 * r.nextFloat() - 1) * std::exp (-x / 0.012)); s.l[(size_t) i] = s.r[(size_t) i] = v; top = jmax (top, std::abs (v)); } const float g = Decibels::decibelsToGain (peakDb) / top; for (auto* v : { &s.l, &s.r }) for (auto& x : *v) x *= g; return s; };
    struct Set { float att, sus; const char* name; }; float all = 0;
    for (const auto& k : { Set { 1, 0, "Attack +100%" }, Set { -1, 0, "Attack -100%" }, Set { 0, 1, "Sustain +100%" }, Set { 0.3f, -1, "Attack +30%, Sustain -100%" } })
    {
        std::vector<float> g[2]; float hit[2] {}, body[2] {}; int j = 0; for (const float level : { -24.0f, -3.0f }) { Bare t ("trans"); t.set ("att", k.att); t.set ("sus", k.sus); const auto in = drum (level), out = t.go (in); g[j] = cut (in, out); const float amp = Decibels::decibelsToGain (level); double a = 0, b = 0, c = 0, d = 0; for (int i = 2400; i < 2400 + 480; ++i) { a += out.l[(size_t) i] * out.l[(size_t) i]; b += in.l[(size_t) i] * in.l[(size_t) i]; } for (int i = 2400 + 4800; i < 2400 + 14400; ++i) { c += out.l[(size_t) i] * out.l[(size_t) i]; d += in.l[(size_t) i] * in.l[(size_t) i]; } hit[j] = dB (std::sqrt (a / b)); body[j] = dB (std::sqrt (c / d)); ignoreUnused (amp); ++j; }
        const auto ref = drum (0); float worst = 0; for (int i = 2400; i < 24000; ++i) if (std::abs (ref.l[(size_t) i]) > 0.01f) worst = jmax (worst, std::abs (g[0][(size_t) i] - g[1][(size_t) i])); all = jmax (all, worst); check (worst < 0.5f, String (k.name) + ": kazanc farki " + String (worst, 3) + " dB");
        say (String (k.name) + ": ilk 10 ms " + String (hit[0], 2) + " / " + String (hit[1], 2) + " dB, govde " + String (body[0], 2) + " / " + String (body[1], 2) + " dB (-24 / -3 dBFS), egriler arasi en buyuk fark " + String (worst, 3) + " dB");
    }
    // Zipper / click: on a sudden attack the gain moves smoothly from sample to sample; with a steady level it does not move
    { Bare t ("trans"); t.set ("att", 1); const auto in = steps ({ { 0.3, -40 }, { 0.3, -6 } }); const auto g = cut (in, t.go (in)); float jump = 0, bend = 0, still = 0; for (size_t i = 14000; i + 2 < 20000; ++i) { jump = jmax (jump, std::abs (g[i + 1] - g[i])); bend = jmax (bend, std::abs (g[i + 2] - 2 * g[i + 1] + g[i])); } for (size_t i = 9600; i < 14000; ++i) still = jmax (still, std::abs (g[i + 1] - g[i])); check (jump < 0.6f && still < 0.001f, "kazanc adimi " + String (jump, 3) + " dB/ornek, sabit seste " + String (still, 5)); say ("34 dB'lik ani atak, Attack +100%: ornek basina en cok " + String (jump, 2) + " dB kazanc adimi (0.7 ms yumusatma), sabit seste " + String (still, 5) + " dB"); }
    { One o ("trans"); o.set ("att", 1); Sig in (48000); for (int i = 0; i < 48000; ++i) in.l[(size_t) i] = in.r[(size_t) i] = 0.25f * (float) std::sin (tau * 200 * i / 48000) * (i % 12000 < 6000 ? 0.05f : 1.0f); const auto out = o.go (in); const float a = kink (in, 1000, 48000), b = kink (out, 1000, 48000); check (b < 8.5f * a, "klik yok: kirilma " + String (b / a, 2) + " kat"); say ("200 Hz sinuste ani giris: cikistaki en sert kirilma girisin " + String (b / a, 2) + " kati (+18 dB kazanc = 7.9 kat)"); }
    check (all < 0.5f, "seviyeden bagimsiz");
}

void deltaTests()
{
    auto level = [] (const Sig& s, int from) { return dB (peak (s, from)); }; auto in = testSignal (48000 * 3); for (auto* v : { &in.l, &in.r }) for (auto& x : *v) x *= 0.6f; const float loud = level (in, 0);
    auto module = [&] (const String& name, const char* type, std::function<void (One&)> prep, float limit = -90)
    {
        One o (type); prep (o); o.sync(); o.go (in); o.m->delta = true; const auto out = o.go (in); const float d = level (out, 24000); check (d < limit, name + ": Delta " + String (d, 1) + " dB"); check (allocs == 0, "bellek ayrilmadi"); say (name + " (gecikme " + String (o.lat()) + "): notr Delta " + String (d, 1) + " dBFS");
    };
    say ("test sinyali tepesi " + String (loud, 1) + " dBFS");
    module ("Pro EQ Linear Phase", "proeq", [] (One& o) { o.band (1, 0, 200, 0, 1); o.band (2, 2, 6000, 0, 1); o.set ("phase", 2); });
    module ("Pro EQ Natural Phase", "proeq", [] (One& o) { o.band (1, 0, 200, 0, 1); o.set ("phase", 1); }); module ("Pro EQ Zero Latency", "proeq", [] (One& o) { o.band (1, 0, 200, 0, 1); o.set ("phase", 0); });
    module ("Limiter", "limit", [] (One& o) { o.set ("ceil", 0); });
    module ("Spectral FX", "spect", [] (One&) {});
    for (int q = 0; q < 3; ++q) module ("Drive " + String (1 << q) + "x", "dist", [q] (One& o) { o.set ("type", 2); o.set ("drive", 0); o.set ("out", 0); o.set ("os", (float) q); });
    module ("Drive Mix %40", "dist", [] (One& o) { o.set ("type", 2); o.set ("drive", 0); o.set ("out", 0); o.set ("os", 2); o.set ("mix", 0.4f); });
    module ("Multiband OTT", "multi", [] (One& o) { o.set ("depth", 0); });
    module ("Compressor", "comp", [] (One& o) { o.set ("ratio", 1); }); module ("Compressor FET", "comp", [] (One& o) { o.set ("mode", 1); o.set ("ratio", 1); });

    // Main output: protection modes, chain latency, parallel, Mid/Side and band split
    auto master = [&] (const String& name, std::function<void (One&)> prep) { One o ("proeq"); o.band (1, 0, 200, 0, 1); o.set ("phase", 2); prep (o); o.sync(); o.go (in); o.p->rack.delta = true; const auto out = o.go (in); const float d = level (out, 48000); check (d < -90, "Master, " + name + ": Delta " + String (d, 1) + " dB"); say ("Master Delta, " + name + " (gecikme " + String (o.lat()) + "): " + String (d, 1) + " dBFS"); };
    master ("koruma Off", [] (One&) {}); master ("TP Limit", [] (One& o) { o.p->rack.master->find ("prot")->setValue (2); }); master ("Soft Clip", [] (One& o) { o.p->rack.master->find ("prot")->setValue (1); });
    master ("Limiter zinciri", [] (One& o) { auto l = o.p->rack.addInternal (0, -1, "limit"); l->find ("ceil")->setValue (0); }); master ("Mid/Side", [] (One& o) { o.p->rack.setBands (kMidSide); }); master ("4 bant, dogrusal", [] (One& o) { o.p->rack.setBands (4); o.p->rack.setLinearSplit (true); });

    // With a real change the difference is exactly "processed - clean"
    { auto make2 = [] { auto o = std::make_unique<One> ("proeq"); o->band (1, 0, 300, 9, 1); o->set ("phase", 2); o->sync(); return o; }; auto a = make2(), b = make2(), c = make2(); c->m->delta = true; const auto wet = a->go (in); b->m->bypass = true; const auto dry = b->go (in), d = c->go (in); float worst = 0; for (int i = 48000; i < in.size(); ++i) worst = jmax (worst, std::abs (d.l[(size_t) i] - (wet.l[(size_t) i] - dry.l[(size_t) i]))); check (worst < 1.0e-5f && level (d, 48000) > -40, "Delta = islenmis - temiz: hata " + String (dB (worst), 0) + " dB"); say ("+9 dB zilde Delta " + String (level (d, 48000), 1) + " dBFS, 'islenmis - temiz' farkindan sapma " + String (dB (worst), 0) + " dB"); }
    // Switching on and off does not click; the clean sound passes in bypass; it is not saved
    { One o ("comp"); o.set ("thr", -30); const auto s = sine (150, 48000 * 2, 0.4f); Host h; o.p->setPlayHead (&h); Sig out (s.size()); for (int i = 0; i < s.size(); i += 480) { if (i % 14400 == 7200) o.m->delta = ! o.m->delta; AudioBuffer<float> b (4, 480); b.clear(); for (int k = 0; k < 480; ++k) { b.setSample (0, k, s.l[(size_t) (i + k)]); b.setSample (1, k, s.r[(size_t) (i + k)]); } MidiBuffer mb; o.p->processBlock (b, mb); for (int k = 0; k < 480; ++k) { out.l[(size_t) (i + k)] = b.getSample (0, k); out.r[(size_t) (i + k)] = b.getSample (1, k); } } o.p->setPlayHead (nullptr); const float k = kink (out, 4800, out.size()); check (k < 0.002f, "Delta gecisi klik yapmiyor: " + String (k, 5)); }
    { One o ("comp"); o.set ("thr", -40); o.m->bypass = true; o.m->delta = true; o.go (in); const auto out = o.go (in); check (diff (in, out, 4800) < 1.0e-6f, "bypass'taki efektte Delta yok sayilir"); MemoryBlock mb; o.m->bypass = false; o.p->rack.delta = true; o.p->getStateInformation (mb); RafProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize()); bool any = q.rack.delta; for (auto* m : q.rack.lane (0).modules) any |= m->delta; check (! any && q.rack.lane (0).modules.size() == 1, "proje yeniden acilinca Delta kapali"); }
}
