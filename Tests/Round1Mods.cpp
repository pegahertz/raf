// 2.3: modulators driving modulators, and the Pitch Tracker
#include "Bench.h"
#include "PitchTracker.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }

// Runs in small blocks; fn (end sample) is called after each block
template <typename Fn> Sig walk (RafProcessor& p, const Sig& in, int block, Fn&& fn, const Sig* side = nullptr)
{
    Host h; p.setPlayHead (&h); Sig out (in.size());
    for (int o = 0; o < in.size(); o += block)
    {
        const int n = jmin (block, in.size() - o); AudioBuffer<float> b (p.getTotalNumInputChannels(), n); b.clear();
        for (int i = 0; i < n; ++i) { b.setSample (0, i, in.l[(size_t) (o + i)]); b.setSample (1, i, in.r[(size_t) (o + i)]); if (side != nullptr && b.getNumChannels() > 3) { b.setSample (2, i, side->l[(size_t) (o + i)]); b.setSample (3, i, side->r[(size_t) (o + i)]); } }
        MidiBuffer m; countAllocs = true; p.processBlock (b, m); countAllocs = false;
        for (int i = 0; i < n; ++i) { out.l[(size_t) (o + i)] = b.getSample (0, i); out.r[(size_t) (o + i)] = b.getSample (1, i); }
        h.advance (n); fn (o + n);
    }
    p.setPlayHead (nullptr); return out;
}
template <typename Fn> Sig tone (double sr, double seconds, Fn&& hz, float amp = 0.5f, bool saw = false)
{
    Sig s ((int) (sr * seconds)); double ph = 0;
    for (int i = 0; i < s.size(); ++i) { ph += hz (i / sr) / sr; ph -= std::floor (ph); s.l[(size_t) i] = s.r[(size_t) i] = amp * (float) (saw ? 2 * ph - 1 : std::sin (tau * ph)); }
    return s;
}
Sig noise (int n, float amp, int seed = 3) { Sig s (n); Random r (seed); for (int i = 0; i < n; ++i) { s.l[(size_t) i] = amp * (2 * r.nextFloat() - 1); s.r[(size_t) i] = amp * (2 * r.nextFloat() - 1); } return s; }
void append (Sig& a, const Sig& b) { a.l.insert (a.l.end(), b.l.begin(), b.l.end()); a.r.insert (a.r.end(), b.r.begin(), b.r.end()); }

struct Tracked
{
    One o; PitchTracker* t; Modulator::Ptr keep;
    explicit Tracked (double sr = 48000, const char* fx = "comb", const char* param = "freq") : o (fx, sr)
    {
        keep = o.p->rack.addModulator ("pitch"); t = dynamic_cast<PitchTracker*> (keep.get());
        o.p->rack.link (keep->id, *o.m, *o.m->find (param)); o.sync();
    }
    void set (const char* id, float v) { keep->find (id)->setValue (v); }
};
double cents (double note, double hz) { return 100 * (note - (69 + 12 * std::log2 (hz / 440))); }
}

void crossMod()
{
    // 1) A source acts within the same 32-sample chunk even if it comes AFTER its target in the list
    for (const bool ordered : { true, false })
    {
        auto p = make(); auto& r = p->rack; auto lfo = r.addModulator ("lfo"), fol = r.addModulator ("follow"); lfo->find ("shape")->setValue (4); lfo->find ("sync")->setValue (0); lfo->find ("rate")->setValue (0.02f); lfo->find ("depth")->setBase (0); fol->find ("att")->setValue (0.5f);
        r.connect (fol->id, lfo->id, "depth", 1); r.connect (lfo->id, r.lane (0).id, "gain", 0.1f);
        auto t = r.toTree (false); check ((bool) t["modOrder"], "yeni bag dogru sirayi acar"); if (! ordered) { t.removeProperty ("modOrder", nullptr); r.fromTree (t); }
        check ((bool) r.toTree (false)["modOrder"] == ordered, "eski projede geriye giden bag: liste sirasi korunur");
        int first = -1, heard = -1; Sig in (6400); for (int i = 3200; i < 6400; ++i) in.l[(size_t) i] = in.r[(size_t) i] = 0.5f;
        auto& mods = r.getModulators(); auto *L = mods[0].get(), *F = mods[1].get(); walk (*p, in, 32, [&] (int at) { if (first < 0 && F->out > 0.001f) first = at; if (heard < 0 && std::abs (L->out) > 1.0e-4f) heard = at; });
        check (heard - first == (ordered ? 0 : 32), String (ordered ? "sirali" : "eski sira") + ": gecikme " + String (heard - first) + " ornek");
        say (String (ordered ? "dogru sira" : "eski proje") + ": Follower -> LFO Depth etkisi " + String (heard - first) + " ornek sonra");
    }
    { auto p = make(); auto& r = p->rack; auto a = r.addModulator ("follow"), b = r.addModulator ("lfo"); r.connect (a->id, b->id, "rate", 0.3f); auto t = r.toTree (false); t.removeProperty ("modOrder", nullptr); r.fromTree (t); check ((bool) r.toTree (false)["modOrder"], "ileri giden bag eski projede de ayni sonucu verir: dogru sira acik"); }

    // 2) A Follower drives the LFO depth: the LFO output opens and closes with the envelope
    {
        auto p = make(); auto& r = p->rack; auto lfo = r.addModulator ("lfo"), fol = r.addModulator ("follow"); lfo->find ("sync")->setValue (0); lfo->find ("rate")->setValue (20); lfo->find ("depth")->setBase (0);
        r.connect (fol->id, lfo->id, "depth", 1); r.connect (lfo->id, r.lane (0).id, "gain", 0.1f);
        float quiet = 0, loud = 0, off = 0; auto in = sine (200, 48000, 0.02f); append (in, sine (200, 48000, 0.8f)); walk (*p, in, 32, [&] (int at) { const float d = lfo->find ("depth")->live, e = fol->out, x = std::abs (lfo->out.load()); if (at > 24000 && at < 48000) quiet = jmax (quiet, x); if (at > 72000) { loud = jmax (loud, x); off = jmax (off, std::abs (d - e)); } });
        check (quiet < 0.03f && loud > 0.6f && loud < 0.9f, "Follower -> Depth: kisik " + String (quiet, 3) + ", yuksek " + String (loud, 3)); check (off < 0.1f, "derinlik zarfi izler"); say ("Follower -> LFO Depth: kisik seste " + String (quiet, 3) + ", yuksek seste " + String (loud, 3)); check (allocs == 0, "bellek ayrilmadi");
    }

    // 3) Loops: LFO 1 <-> LFO 2, a self connection and a ring of 24 modulators. The result must be finite, bounded and repeatable
    for (const int count : { 2, 24 })
    {
        auto render = [&] (float& top)
        {
            One o ("filter"); auto& r = o.p->rack; const char* const kinds[] { "lfo", "lfo", "steps", "env", "follow", "pitch" }; std::vector<Modulator::Ptr> m; for (int i = 0; i < count; ++i) m.push_back (r.addModulator (kinds[i % 6]));
            for (auto& x : m) if (auto* s = x->find ("sync"); s != nullptr && x->type != "env") s->setValue (0);
            auto wire = [&] (int a, int b, const char* id, float amt) { if (m[(size_t) b]->find (id) != nullptr) check (r.connect (m[(size_t) a]->id, m[(size_t) b]->id, id, amt) != nullptr, String ("bag kuruldu: ") + id); };
            wire (0, 1, "rate", 1); wire (1, 0, "depth", -1); wire (1, 0, "rate", 1); wire (0, 1, "phase", 1); wire (1, 1, "smooth", 0.7f); wire (0, 0, "rate", 0.9f);
            for (int i = 0; count > 2 && i < count; ++i) for (const char* id : { "depth", "smooth", "phase", "glide", "rate", "conf", "att" }) wire (i, (i + 1) % count, id, (i % 2) != 0 ? 1.0f : -1.0f);
            r.connect (m[0]->id, o.m->id, "cut", 0.8f); r.connect (m[1]->id, o.m->id, "res", 0.8f); auto in = testSignal (48000 * 8); int bad = 0; auto out = walk (*o.p, in, 256, [&] (int) { for (auto& x : m) { const float v = x->out; if (! finiteBits (v)) ++bad; else top = jmax (top, std::abs (v)); } });
            check (bad == 0 && finite (out) && r.repairs == 0, "dongu: NaN / Inf yok"); check (peak (out) < 4, "dongu: patlama yok, tepe " + String (peak (out), 2)); check (allocs == 0, "dongu: bellek ayrilmadi"); return out;
        };
        float a = 0, b = 0; const auto x = render (a), y = render (b); check (a <= 1.0001f, "cikislar -1..1 icinde: " + String (a, 4)); check (diff (x, y) == 0, "ayni dongu ayni sonucu verir"); say (String (count) + " modulatorluk dongu: 8 s, en yuksek cikis " + String (a, 3) + ", ses tepesi " + String (peak (x), 2) + ", NaN yok");
    }
}

void pitchTests()
{
    using Fn = std::function<double (double)>;
    // 1) Fixed notes, three waves, four sample rates
    float worst = 0; double slowest = 0;
    for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (const bool saw : { false, true }) for (const double hz : { 32.7, 41.2, 55.0, 82.41, 110.0, 220.0, 440.0, 880.0 })
    {
        if (saw && sr > 100000) continue; Tracked t (sr); const auto in = tone (sr, 0.6, [hz] (double) { return hz; }, 0.4f, saw); int locked = -1; float e = 0;
        walk (*t.o.p, in, 32, [&] (int at) { const float c = (float) std::abs (cents (t.t->noteUi, hz)); if (! t.t->knownUi) return; if (locked < 0 && c < 15) locked = at; if (at > sr * 0.3) e = jmax (e, c); });
        check (locked > 0 && e < 5, String (hz, 1) + " Hz " + (saw ? "testere" : "sinus") + " @ " + String (sr, 0) + ": " + String (e, 2) + " cent"); worst = jmax (worst, e); if (sr == 48000.0) { slowest = jmax (slowest, 1000.0 * locked / sr); if (hz == 55.0 || hz == 440.0) say (String (saw ? "testere " : "sinus ") + String (hz, 0) + " Hz: ilk kilit " + String (1000.0 * locked / sr, 0) + " ms, sapma " + String (e, 2) + " cent"); }
    }
    say ("sabit notalar 32.7 - 880 Hz: en buyuk sapma " + String (worst, 2) + " cent, en gec kilit " + String (slowest, 0) + " ms");

    // 2) Continuous 55 -> 220 Hz sweep. A pitch is known only after a few periods: the deviation is given as it is and with the analysis delay aligned
    for (const double secs : { 8.0, 2.0 })
    {
        Tracked t; const Fn f = [secs] (double x) { return 55 * std::pow (4.0, jlimit (0.0, 1.0, (x - 0.5) / secs)); }; std::vector<std::pair<double, double>> got; walk (*t.o.p, tone (48000, secs + 1, f), 32, [&] (int at) { got.push_back ({ at / 48000.0, (double) t.t->noteUi }); });
        double best = 1.0e9, lag = 0, raw = 0; int jumps = 0; for (double d = 0; d < 0.08; d += 0.001) { double m = 0; for (auto& g : got) if (g.first > 0.4) m = jmax (m, std::abs (cents (g.second, f (g.first - d)))); if (d == 0) raw = m; if (m < best) { best = m; lag = d; } }
        for (size_t i = 1; i < got.size(); ++i) if (got[i].first > 0.4 && std::abs (got[i].second - got[i - 1].second) > 0.5) ++jumps;
        check (best < 15 && jumps == 0, "tarama " + String (secs, 0) + " s: " + String (best, 1) + " cent, sicrama " + String (jumps)); if (secs > 4) check (raw < 15, "yavas tarama hizalamasiz da 15 cent icinde: " + String (raw, 1));
        say ("55 -> 220 Hz, " + String (secs, 0) + " s: anlik sapma en cok " + String (raw, 1) + " cent; " + String (lag * 1000, 0) + " ms analiz gecikmesi hizalaninca " + String (best, 1) + " cent, sicrama " + String (jumps));
    }
    // 3) 808: pitch dropping quickly from 220 Hz to 55 Hz and a decaying sound. The note must stay fixed in the tail
    {
        Tracked t; double ph = 0; Sig in (96000); for (int i = 0; i < 96000; ++i) { const double x = i / 48000.0; ph += (55 + 165 * std::exp (-x / 0.02)) / 48000; in.l[(size_t) i] = in.r[(size_t) i] = 0.8f * (float) (std::tanh (1.6 * std::sin (tau * ph)) * std::exp (-x / 0.35)); }
        double e = 0; int at0 = -1; walk (*t.o.p, in, 32, [&] (int at) { const double c = std::abs (cents (t.t->noteUi, 55)); if (at0 < 0 && t.t->knownUi && c < 15) at0 = at; if (at > 9600) e = jmax (e, c); }); check (at0 > 0 && at0 < 9600 && e < 15, "808: " + String (e, 1) + " cent, oturma " + String (at0 / 48.0, 0) + " ms"); check (PitchTracker::noteName (t.t->noteUi) == "A1", "nota adi A1"); say ("808 (220 -> 55 Hz dusus): " + String (at0 / 48.0, 0) + " ms'de A1'e oturuyor, sonraki 1.8 s boyunca en cok " + String (e, 1) + " cent");
    }
    // 4) Unreadable sounds do not change the last note
    {
        Tracked t; auto a4 = tone (48000, 0.5, [] (double) { return 440.0; }); const int n0 = a4.size(); append (a4, noise (48000 * 6, 0.5f)); append (a4, Sig (48000)); const int n1 = a4.size();
        for (const auto& chord : { std::vector<double> { 220, 277.18, 329.63 }, std::vector<double> { 261.63, 311.13, 392, 466.16 }, std::vector<double> { 174.61, 246.94, 311.13, 415.3 } }) { Sig c (48000 * 2); for (int i = 0; i < c.size(); ++i) for (double f : chord) c.l[(size_t) i] = c.r[(size_t) i] = c.l[(size_t) i] + 0.15f * (float) std::sin (tau * f * i / 48000); append (a4, c); }
        double inNoise = 0, inChord = 0; bool held = false; walk (*t.o.p, a4, 32, [&] (int at) { const double c = std::abs (cents (t.t->noteUi, 440)); if (at > n0 && at < n1) { inNoise = jmax (inNoise, c); if (at > n0 + 24000) held |= t.t->holdUi; } if (at > n1) inChord = jmax (inChord, c); });
        check (inNoise < 5 && held, "beyaz gurultu ve sessizlikte nota sabit: " + String (inNoise, 2) + " cent"); check (inChord < 5, "akorlarda nota sabit: " + String (inChord, 1) + " cent"); say ("A4'ten sonra 6 s beyaz gurultu + 1 s sessizlik: sapma " + String (inNoise, 2) + " cent; uc akor: " + String (inChord, 1) + " cent");
        Tracked n; bool any = false; for (int seed = 1; seed < 5; ++seed) walk (*n.o.p, noise (48000 * 4, 0.5f, seed), 256, [&] (int) { any |= n.t->knownUi; }); check (! any, "yalniz gurultu hicbir zaman nota uretmez");
        Tracked low; low.set ("conf", 0.2f); int moved = 0; float last = 0; walk (*low.o.p, noise (48000 * 4, 0.5f), 256, [&] (int) { if (std::abs (low.t->noteUi - last) > 1) ++moved; last = low.t->noteUi; }); say ("ayni gurultu, Confidence %20: " + String (moved) + " sicrama (varsayilan %85: 0)");
    }
    // 5) Targets follow the note one to one; turning the knob up moves them above it by the same ratio
    struct Case { const char *fx, *param; bool notes; }; for (const auto& c : { Case { "comb", "freq", false }, Case { "reson", "note", true }, Case { "filter", "cut", false }, Case { "proeq", "b1_freq", false } })
    {
        Tracked t (48000, c.fx, c.param); auto* p = t.o.m->find (c.param); check (p->base == 0 && t.o.p->rack.findConnection (t.keep->id, t.o.m->id, c.param)->amount == 1, String (c.fx) + ": yeni bag bire bir takip"); if (String (c.fx) == "proeq") t.o.band (1, 0, 20, 6, 2); p->setBase (0);
        double e = 0; for (const double hz : { 55.0, 110.0, 146.83, 220.0, 440.0 }) { walk (*t.o.p, tone (48000, 0.4, [hz] (double) { return hz; }), 480, [] (int) {}); const double v = p->def.toValue (p->live); e = jmax (e, std::abs (c.notes ? 100 * (v - (69 + 12 * std::log2 (hz / 440))) : 1200 * std::log2 (v / hz))); } check (e < 15, String (c.fx) + " hedefi " + String (e, 2) + " cent sapiyor");
        p->setBase (c.notes ? 12.0f / 72 : p->def.toNorm (p->def.min * 2)); walk (*t.o.p, tone (48000, 0.4, [] (double) { return 110.0; }), 480, [] (int) {}); const double v = p->def.toValue (p->live), up = c.notes ? 100 * (v - 57) : 1200 * std::log2 (v / 220); check (std::abs (up) < 15, String (c.fx) + ": bir oktav yukari kaydirma " + String (up, 1) + " cent"); say (String (c.fx) + "." + c.param + ": notayi en cok " + String (e, 2) + " cent sapmayla izliyor, +1 oktav kaydirma dogru"); check (allocs == 0, "bellek ayrilmadi");
    }
    // 6) Sidechain source without crosstalk: a note in the main sound does not interfere
    { Tracked t; t.set ("src", 1); const auto in = tone (48000, 0.6, [] (double) { return 440.0; }), sc = tone (48000, 0.6, [] (double) { return 92.5; }); walk (*t.o.p, in, 64, [] (int) {}, &sc); check (std::abs (cents (t.t->noteUi, 92.5)) < 5 && PitchTracker::noteName (t.t->noteUi) == "F#2", "Sidechain: " + PitchTracker::noteName (t.t->noteUi)); t.o.p->rack.changed(); check (t.o.lat() == 0, "ses gecikmesi eklenmedi"); }
    // 7) Runs without a connection while its card is open, stops when it closes
    { auto p = make(); auto m = p->rack.addModulator ("pitch"); auto* t = dynamic_cast<PitchTracker*> (m.get()); const auto in = tone (48000, 0.3, [] (double) { return 110.0; }); walk (*p, in, 128, [] (int) {}); check (! t->knownUi, "bagli degil ve kart kapali: hesaplanmaz"); walk (*p, in, 128, [&] (int) { m->watch = 4800; }); check (t->knownUi && PitchTracker::noteName (t->noteUi) == "A2", "kart acikken nota gorunur"); }
    // 8) CPU load
    { const auto in = tone (48000, 10, [] (double x) { return 60 + 20 * x; }, 0.4f, true); double with = 1.0e9, without = 1.0e9; for (int k = 0; k < 3; ++k) { Tracked t; double a = 0; run (*t.o.p, in, { 256 }, false, &a); with = jmin (with, a); One o ("comb"); double b = 0; run (*o.p, in, { 256 }, false, &b); without = jmin (without, b); } const double load = (with - without) * 10; timing (load < 1.5, "yuk %" + String (load, 2)); say ("islemci yuku: bir cekirdegin %" + String (load, 2) + "'si (30 Hz'e kadar)"); }
}
