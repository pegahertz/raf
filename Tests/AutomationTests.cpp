#include "TestCommon.h"
// Automation tests without a UI: only the host parameter is changed, as FL does, and the result is measured from the audio output and from the LFO itself.

// A host that drives a parameter over time. value: time within 0..1 -> parameter value
struct AutoRun { Sig out; std::vector<float> lfo, phase; };
static AutoRun automate (RafProcessor& p, const Sig& in, AudioProcessorParameter* hp, const std::function<float (double)>& value, Modulator* watch, int block = 32, bool playing = true)
{
    Host h; h.playing = playing; p.setPlayHead (&h); AutoRun r; r.out = Sig (in.size());
    for (int o = 0; o < in.size();)
    {
        const int n = jmin (block, in.size() - o); if (hp != nullptr) hp->setValue (value ((double) o / in.size())); AudioBuffer<float> b (p.getTotalNumInputChannels(), n); b.clear(); for (int i = 0; i < n; ++i) { b.setSample (0, i, in.l[(size_t) (o + i)]); b.setSample (1, i, in.r[(size_t) (o + i)]); }
        MidiBuffer m; countAllocs = true; p.processBlock (b, m); countAllocs = false; for (int i = 0; i < n; ++i) { r.out.l[(size_t) (o + i)] = b.getSample (0, i); r.out.r[(size_t) (o + i)] = b.getSample (1, i); } if (watch != nullptr) { r.lfo.push_back (watch->out.load()); r.phase.push_back (watch->phaseUi.load()); } o += n; h.advance (n);
    }
    p.setPlayHead (nullptr); return r;
}
// Frequency from the envelope of a sine gated by a square LFO: how many times it went from loud to silent
static double tremoloHz (const Sig& s, int from, int to)
{
    int edges = 0; bool high = false; int first = -1, last = -1; for (int o = from; o + 96 <= to; o += 96) { float pk = 0; for (int i = o; i < o + 96; ++i) pk = jmax (pk, std::abs (s.l[(size_t) i])); if (! high && pk > 0.3f) { high = true; if (first < 0) first = o; else ++edges; last = o; } else if (high && pk < 0.05f) high = false; } return edges == 0 ? 0 : edges * 48000.0 / (last - first);
}
// Frequency from the number of turns of the LFO phase (one reading per block)
static double phaseHz (const std::vector<float>& ph, int block, size_t from, size_t to) { double turns = 0; for (size_t i = from + 1; i < to; ++i) { double d = ph[i] - ph[i - 1]; if (d < 0) d += 1; if (d < 0.5) turns += d; } return turns / ((double) (to - from - 1) * block / 48000.0); }

void automation()
{
    // A rack that gates Gain with a square LFO: the LFO rate is counted from the audio output
    struct Rig { std::unique_ptr<RafProcessor> p = make(); Module::Ptr g; Modulator::Ptr l; explicit Rig (bool sync, int trig = 0) { auto& r = p->rack; g = r.addInternal (0, -1, "gain"); g->find ("gain")->setValue (0); l = r.addModulator ("lfo"); l->find ("shape")->setValue (4); l->find ("sync")->setBase (sync ? 1.0f : 0.0f); l->find ("trig")->setValue ((float) trig); r.connect (l->id, g->id, "gain", -1.0f); } const char* rate() const { return l->find ("sync")->base >= 0.5f ? "div" : "rate"; } };
    auto line = [] (const String& s) { std::cout << "param " << s << std::endl; };
    const Sig tone = sine (2000, 192000);

    // (a) Macro 1-8 are first-class host parameters
    for (int i = 0; i < kNumMacros; ++i)
    {
        auto p = make(); auto* m = hp (*p, ("macro" + String (i + 1)).toRawUTF8()); GestureLog g; m->addListener (&g); p->rack.macros->params[i]->setByUser (0.4f); check (m->isAutomatable() && g.begins == 1 && g.ends == 1 && g.values == 1 && std::abs (m->getValue() - 0.4f) < 1.0e-6f, "Macro " + String (i + 1) + " otomatize edilebilir ve FL'e bildiriyor"); m->removeListener (&g);
    }
    {   // (b) Macro 1 -> Filter Cutoff + LFO 1 Rate; the host sweeps 0 -> 1
        for (bool sync : { false, true })
        {
            auto p = make(); auto& r = p->rack; auto f = r.addInternal (0, -1, "filter"); f->find ("cut")->setBase (0.2f); auto l = r.addModulator ("lfo"); auto pan = r.addInternal (1, -1, "gain"); l->find ("sync")->setBase (sync ? 1.0f : 0.0f); l->find ("trig")->setValue (1); l->find (sync ? "div" : "rate")->setBase (0.3f); r.connect (l->id, pan->id, "pan", 0.1f); r.connect (Rack::macroSourceId (0), f->id, "cut", 0.7f); r.connect (Rack::macroSourceId (0), l->id, sync ? "div" : "rate", 0.5f);
            Random rn (3); Sig noise (240000); for (int i = 0; i < noise.size(); ++i) noise.l[(size_t) i] = noise.r[(size_t) i] = 0.4f * rn.nextFloat() - 0.2f; auto a = automate (*p, noise, hp (*p, "macro1"), [] (double t) { return (float) t; }, l.get());
            auto bright = [&] (int from, int to) { double d = 0, e = 0; for (int i = from + 1; i < to; ++i) { d += std::pow (a.out.l[(size_t) i] - a.out.l[(size_t) i - 1], 2); e += std::pow (a.out.l[(size_t) i], 2); } return std::sqrt (d / jmax (1.0e-12, e)); }; const double b0 = bright (4800, 48000), b1 = bright (192000, 238000); const size_t n = a.phase.size(); const double h0 = phaseHz (a.phase, 32, 0, n / 6), h1 = phaseHz (a.phase, 32, n * 5 / 6, n);
            line (String ("Macro 1 supurme, Sync ") + (sync ? "ON " : "OFF") + "  filtre parlakligi " + String (b0, 3) + " -> " + String (b1, 3) + "   LFO " + String (h0, 2) + " -> " + String (h1, 2) + " Hz"); check (b1 > b0 * 3, "macro otomasyonu filtreyi aciyor"); check (h1 > h0 * 4, "macro otomasyonu LFO hizini artiriyor"); check (r.macros->params[0]->base > 0.99f && f->find ("cut")->live > 0.8f, "knob gostergeleri otomasyonu izliyor");
        }
    }
    for (bool sync : { true, false }) for (int trig : { 0, 1 })
    {   // (c) LFO 1 Rate -> Host Param: at fixed values the measured frequency matches the target
        Rig q (sync, trig); auto* par = q.l->find (q.rate()); const int slot = q.p->rack.assignHostSlot (q.l->id, q.rate()); auto* h = hp (*q.p, ("host" + String (slot + 1)).toRawUTF8()); String t; double last = 0;
        for (float n : { 0.55f, 0.65f, 0.75f })
        {
            const float v = par->def.toValue (n); const double want = sync ? hostBpm / 60.0 / SyncDiv::beats ((int) v) : v; auto a = automate (*q.p, tone, h, [n] (double) { return n; }, q.l.get(), 256); const double got = tremoloHz (a.out, 9600, 192000), ph = phaseHz (a.phase, 256, 40, a.phase.size()); t << String (got, 2) << " (hedef " << String (want, 2) << ")  "; check (std::abs (got - want) < want * 0.06 && std::abs (ph - want) < want * 0.03, "Host Param -> LFO Rate " + String (sync ? "Sync" : "Hz") + ": " + String (got) + " / " + String (want)); check (got > last, "hiz artiyor"); last = got; check (std::abs (par->base - n) < 1.0e-5f, "knob otomasyonu gosteriyor");
        }
        auto dn = automate (*q.p, tone, h, [] (double) { return 0.55f; }, q.l.get(), 256); check (tremoloHz (dn.out, 9600, 192000) < last * 0.7, "hiz geri iniyor"); line (String ("Host Param -> LFO Rate, Sync ") + (sync ? "ON " : "OFF") + (trig ? " Free  " : " Song  ") + t);
    }
    {   // (d) If Sync changes AFTER binding, automation must keep driving the same knob
        for (bool sync : { true, false })
        {
            Rig q (sync); q.p->rack.assignHostSlot (q.l->id, q.rate()); auto* h = hp (*q.p, "host1"); q.l->find ("sync")->setBase (sync ? 0.0f : 1.0f); q.p->rack.commit(); double hz[2]; for (int i = 0; i < 2; ++i) { auto a = automate (*q.p, tone, h, [i] (double) { return i ? 0.75f : 0.55f; }, q.l.get(), 256); hz[i] = tremoloHz (a.out, 9600, 192000); } line (String ("Sync ") + (sync ? "ON -> OFF" : "OFF -> ON") + " sonrasi ayni Host Param: " + String (hz[0], 2) + " -> " + String (hz[1], 2) + " Hz"); check (hz[1] > hz[0] * 1.5, "Sync degisince otomasyon LFO Rate'i surmeye devam ediyor");
        }
    }
    {   // (e) The knob shows automation on an LFO that drives nothing and on a disabled effect too
        auto p = make(); auto& r = p->rack; auto l = r.addModulator ("lfo"); auto f = r.addInternal (0, -1, "filter"); f->bypass = true; auto g = r.addInternal (1, -1, "gain"); r.lane (1).on = false; run (*p, sine (300, 9600), { 256 }); r.assignHostSlot (l->id, "div"); r.assignHostSlot (f->id, "cut"); r.assignHostSlot (g->id, "gain"); for (int i = 0; i < 3; ++i) hp (*p, ("host" + String (i + 1)).toRawUTF8())->setValue (0.23f); run (*p, sine (300, 4800), { 256 }); check (std::abs (l->find ("div")->base - 0.23f) < 1.0e-5f, "bagli olmayan LFO'nun knob'u izliyor " + String (l->find ("div")->base)); check (std::abs (f->find ("cut")->base - 0.23f) < 1.0e-5f, "bypass'taki efektin knob'u izliyor"); check (std::abs (g->find ("gain")->base - 0.23f) < 1.0e-5f, "kapali lane'deki efektin knob'u izliyor");
    }
    {   // (f) Step Seq Rate
        for (bool sync : { true, false }) { auto p = make(); auto& r = p->rack; auto g = r.addInternal (0, -1, "gain"); auto s = r.addModulator ("steps"); s->find ("sync")->setBase (sync ? 1.0f : 0.0f); s->find ("trig")->setValue (1); r.connect (s->id, g->id, "pan", 0.2f); const char* id = sync ? "div" : "rate"; r.assignHostSlot (s->id, id); double hz[2]; for (int i = 0; i < 2; ++i) { auto a = automate (*p, tone, hp (*p, "host1"), [i] (double) { return i ? 0.9f : 0.6f; }, s.get(), 256); hz[i] = phaseHz (a.phase, 256, 40, a.phase.size()) * 16; } const auto* q = s->find (id); auto want = [&] (float n) { const float v = q->def.toValue (n); return sync ? hostBpm / 60.0 / SyncDiv::beats ((int) v) : (double) v; }; check (std::abs (hz[0] - want (0.6f)) < want (0.6f) * 0.05 && std::abs (hz[1] - want (0.9f)) < want (0.9f) * 0.05, "Step Seq Rate otomasyonu: " + String (hz[0]) + " / " + String (want (0.6f)) + ", " + String (hz[1]) + " / " + String (want (0.9f))); }
    }
}
