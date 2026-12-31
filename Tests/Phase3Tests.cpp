// v2.2 measurements: the Mid/Side path, sidechain alignment to the latency inside the rack, Pro EQ's sidechain
#include "ProEq.h"
#include "Bench.h"

namespace
{
Sig noise (int n, float amp, int seed = 5)
{
    Sig s (n); Random r (seed);
    for (int i = 0; i < n; ++i) { s.l[(size_t) i] = amp * (r.nextFloat() * 2 - 1); s.r[(size_t) i] = amp * (r.nextFloat() * 2 - 1); }
    return s;
}
// Main sound and sidechain are given separately
Sig runSide (RafProcessor& p, const Sig& in, const Sig& side, int block)
{
    Host h; p.setPlayHead (&h); Sig out (in.size());
    for (int o = 0; o < in.size(); o += block)
    {
        const int n = jmin (block, in.size() - o); AudioBuffer<float> b (p.getTotalNumInputChannels(), n); b.clear(); MidiBuffer m;
        for (int i = 0; i < n; ++i) { const auto k = (size_t) (o + i); b.setSample (0, i, in.l[k]); b.setSample (1, i, in.r[k]); b.setSample (2, i, side.l[k]); b.setSample (3, i, side.r[k]); }
        countAllocs = true; p.processBlock (b, m); countAllocs = false;
        for (int i = 0; i < n; ++i) { out.l[(size_t) (o + i)] = b.getSample (0, i); out.r[(size_t) (o + i)] = b.getSample (1, i); } h.advance (n);
    }
    p.setPlayHead (nullptr); return out;
}
Sig part (const Sig& s, bool side) { Sig o (s.size()); for (size_t i = 0; i < s.l.size(); ++i) o.l[i] = o.r[i] = 0.5f * (side ? s.l[i] - s.r[i] : s.l[i] + s.r[i]); return o; }
int unequal (const Sig& a, const Sig& b) { int n = 0; for (size_t i = 0; i < a.l.size(); ++i) n += (juce::exactlyEqual (a.l[i], b.l[i]) ? 0 : 1) + (juce::exactlyEqual (a.r[i], b.r[i]) ? 0 : 1); return n; }
void latency (RafProcessor& p) { p.rack.changed(); p.setLatencySamples (p.rack.getLatency()); }
}

//============================================================================== Mid/Side
void midSide()
{
    // 1) Null test: with both lanes empty the output equals the input bit for bit (no tolerance)
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (float amp : { 0.001f, 0.5f, 1.4f })
    {
        auto p = std::make_unique<RafProcessor>(); p->prepareToPlay (sr, 512); p->rack.setBands (kMidSide); latency (*p); const auto in = noise (24000, amp); const int bad = unequal (in, run (*p, in, { 512, 33, 700, 1 }));
        check (bad == 0 && p->getLatencySamples() == 0, "bos Mid/Side, " + String (sr) + " Hz, tepe " + String (amp) + ": farkli sample " + String (bad));
    }
    std::cout << "null testi: 4 ornekleme hizi x 3 seviye, 24000 x 2 sample, farkli sample 0 olmali" << std::endl;

    // 2) Latency in a single lane: the other is aligned sample by sample and the reported latency is right
    for (int lane : { 0, 1 }) for (int kind : { 0, 1, 2, 3 })
    {
        auto p = make(); auto& r = p->rack; r.setBands (kMidSide); const auto in = noise (48000, 0.4f); String name;
        if (kind < 3) { auto m = r.addInternal (lane, -1, "proeq"); m->find ("res")->setValue ((float) kind); m->find ("phase")->setValue (ProEq::linear); m->find ("b1_type")->setValue (eq::bell); m->find ("b1_freq")->setValue (900); m->find ("b1_gain")->setValue (12); m->find ("b1_on")->setValue (1); name = "Linear Phase " + String (kind); }
        else { auto m = r.addInternal (lane, -1, "limit"); m->find ("ceil")->setValue (0); name = "Limiter"; }
        latency (*p); const int L = p->getLatencySamples(); const auto out = run (*p, in, { 512, 100 });      // neither creates DC: the master filter stays out and the other channel is the input itself
        auto same = [&] { auto g = make(); g->rack.addInternal (0, -1, "limit")->find ("ceil")->setValue (0); latency (*g); const auto o = run (*g, part (in, lane == 1), { 512, 100 }); check (g->getLatencySamples() == L, "ayni gecikme"); return diff (o, part (out, lane == 1), 9600); };      // The Limiter has its own DC filter: the reference is the same Limiter processing the same signal outside Mid/Side
        const float other = diff (part (in, lane == 0), part (out, lane == 0), 9600, L), own = kind < 3 ? diff (part (in, lane == 1), part (out, lane == 1), 9600, L) : same(); std::cout << (lane == 0 ? "Mid" : "Side") << " lane'inde " << name << ": PDC " << L << ", obur kanal hizasi " << String (dB (other), 1) << (kind < 3 ? " dB, islenen kanal degisti " : " dB, Mid/Side disindaki Limiter'dan fark ") << String (own, 3) << std::endl;
        check (L > 0 && other < 1.0e-6f && own > (kind < 3 ? 0.05f : -1.0f), name + " lane " + String (lane) + ": obur kanal sample hizali " + String (other, 8)); check (kind < 3 || own < 1.0e-6f, "Limiter Mid/Side icinde de ayni " + String (own, 8));
        // The same band on the other channel: the same EQ in Mid and Side = stereo EQ
        if (kind == 1 && lane == 0)
        {
            auto two = make(); two->rack.setBands (kMidSide); auto st = make(); for (auto* q : { two.get(), st.get() }) for (int k = 0; k < (q == two.get() ? 2 : 1); ++k) { auto m = q->rack.addInternal (k, -1, "proeq"); m->find ("res")->setValue (1); m->find ("phase")->setValue (ProEq::linear); m->find ("b1_freq")->setValue (900); m->find ("b1_gain")->setValue (12); m->find ("b1_on")->setValue (1); }
            latency (*two); latency (*st); const int la = two->getLatencySamples(), lb = st->getLatencySamples(); Sig low = in; for (auto* v : { &low.l, &low.r }) for (auto& x : *v) x *= 0.2f; /* far below the soft ceiling */ const float d = diff (run (*st, low, { 512 }), run (*two, low, { 512 }), 24000, la - lb); check (d < 2.0e-5f, "Mid + Side'da ayni EQ = stereo EQ " + String (d, 7) + " (" + String (la) + "/" + String (lb) + ")"); std::cout << "Mid ve Side'da ayni Linear Phase EQ, stereo EQ ile fark: " << String (dB (d), 1) << " dB" << std::endl;
        }
    }

    // 3) Leakage: with any effect in the Side lane Mid does not change, and in the Mid lane Side does not. The effect itself must not vanish when summed to one channel
    { float worst = 0; String who; for (auto& info : getModuleRegistry()) for (int lane : { 0, 1 })
    {
        const auto in = testSignal (48000); auto p = make(), g = make(); p->rack.setBands (kMidSide); g->rack.setBands (kMidSide); p->rack.addInternal (lane, -1, info.type); g->rack.addInternal (lane, -1, "gain"); latency (*p); latency (*g); auto* x = p->rack.lane (lane).modules[0].get(); const auto o = run (*p, in, { 512 }), ref = x->dcFree() || ! x->addsDc() ? in : run (*g, in, { 512 }); /* gain: the same path, including the master's 5 Hz filter */ const float d = diff (part (ref, lane == 0), part (o, lane == 0), 4800, p->getLatencySamples());
        check (finite (o) && d < 2.0e-6f, info.name + " lane " + String (lane) + ": obur kanala sizinti " + String (d, 8)); if (d > worst) { worst = d; who = info.name; }
        if (lane == 0) { auto q = make(); q->rack.addInternal (0, -1, info.type); latency (*q); Sig mono = part (in, false); const auto s = run (*q, mono, { 512 }); double wide = 0, kept = 0; const int L = q->getLatencySamples(); for (int i = 9600; i + L < s.size(); ++i) { const double x = mono.l[(size_t) i], a = s.l[(size_t) (i + L)] - x, b = s.r[(size_t) (i + L)] - x; wide += 0.5 * (a * a + b * b); kept += 0.25 * (a + b) * (a + b); } const double keep = wide > 1.0e-6 ? std::sqrt (kept / wide) : 1.0; if (keep < 0.6) std::cout << "  not: " << info.name << " mono toplamda etkisinin %" << roundToInt (keep * 100) << "'ini koruyor" << std::endl; }
    } std::cout << "sizinti, " << getModuleRegistry().size() << " efekt x 2 lane: en fazla " << String (dB (worst), 1) << " dB (" << who << ")" << std::endl; }

    // 4) Lane buttons
    {
        const auto in = testSignal (48000); auto p = make(); auto& r = p->rack; r.setBands (kMidSide); auto m = r.addInternal (1, -1, "gain"); m->find ("gain")->setValue (6); latency (*p); const int at = 24000;
        auto side = [&] { p->prepareToPlay (48000, 512); return run (*p, in, { 512 }); }; const auto wide = side(); check (std::abs (rms (part (wide, true), at, 48000) / rms (part (in, true), at, 48000) - 1.995f) < 0.02f, "Side +6 dB genisletiyor");
        r.lane (1).on = false; check (diff (in, side(), at) < 1.0e-5f, "kapali Side temiz gecer"); r.lane (1).on = true; r.lane (1).mute = true; { const auto o = side(); check (peak (part (o, true), at) < 1.0e-5f && diff (part (wide, false), part (o, false), at) < 1.0e-5f, "Side mute: mono"); } r.lane (1).mute = false;
        r.lane (0).solo = true; { const auto o = side(); check (peak (part (o, true), at) < 1.0e-5f && peak (o, at) > 0.1f, "Mid solo"); } r.lane (0).solo = false; r.lane (1).solo = true; { const auto o = side(); check (peak (part (o, false), at) < 1.0e-5f && peak (o, at) > 0.01f, "Side solo " + String (peak (part (o, false), at), 7)); } r.lane (1).solo = false;
        auto after = r.addInternal (2, -1, "gain"); after->find ("gain")->setValue (-60); check (peak (side(), at) < 1.0e-4f, "3. lane toplamdan sonra"); after->find ("gain")->setValue (0); r.lane (1).find ("pan")->setBase (1.0f); { const auto o = side(); r.lane (1).mute = true; const auto mid = side(); float l = 0, q = 0; for (int i = at; i < 48000; ++i) { l = jmax (l, std::abs (o.l[(size_t) i] - mid.l[(size_t) i])); q = jmax (q, std::abs (o.r[(size_t) i] - mid.r[(size_t) i])); } check (l < 1.0e-5f && q > 0.01f, "Pan: Side yalnizca sagda " + String (l, 7)); }
    }
    // 5) Saving, undo, mode change
    {
        auto p = make(); auto& r = p->rack; r.setBands (kMidSide); r.addInternal (1, -1, "reverb"); r.commit(); MemoryBlock mb; p->getStateInformation (mb); auto q = make(); q->setStateInformation (mb.getData(), (int) mb.getSize()); check (q->rack.getBands() == kMidSide && q->rack.lane (1).modules.size() == 1 && q->rack.visibleLanes() >= 2, "Mid/Side projede saklanir");
        r.setBands (3); r.commit(); r.undo(); check (r.getBands() == kMidSide, "geri alma Mid/Side'a doner"); r.setBands (0); check (r.getBands() == 0, "Lanes"); r.setBands (1); check (r.getBands() == 0, "gecersiz deger");
    }
    {
        // Lanes -> Mid/Side -> Multiband -> Mid/Side -> Lanes while playing. The two channels carry different sines: the change must not click
        Sig in (240000); for (int i = 0; i < in.size(); ++i) { in.l[(size_t) i] = 0.4f * (float) std::sin (tau * 220 * i / 48000); in.r[(size_t) i] = 0.3f * (float) std::sin (tau * 330 * i / 48000 + 1); } const float clean = kink (in, 0, in.size());
        for (bool fx : { false, true })
        {
            auto p = make(); auto& r = p->rack; if (fx) { auto m = r.addInternal (0, -1, "gain"); m->find ("gain")->setValue (3); r.addInternal (1, -1, "gain"); } latency (*p); Host h; p->setPlayHead (&h); Sig out (in.size()); const int modes[] { 0, kMidSide, 3, kMidSide, 0 }; const int a0 = allocs;
            for (int o = 0; o < in.size(); o += 480) { if (o % 48000 == 0) r.setBands (modes[o / 48000]); AudioBuffer<float> b (4, 480); b.clear(); MidiBuffer m; for (int i = 0; i < 480; ++i) { b.setSample (0, i, in.l[(size_t) (o + i)]); b.setSample (1, i, in.r[(size_t) (o + i)]); } countAllocs = true; p->processBlock (b, m); countAllocs = false; for (int i = 0; i < 480; ++i) { out.l[(size_t) (o + i)] = b.getSample (0, i); out.r[(size_t) (o + i)] = b.getSample (1, i); } h.advance (480); }
            p->setPlayHead (nullptr); const float k = kink (out, 4800, out.size()); std::cout << "mod gecisi" << (fx ? " (efektli)" : " (bos)") << ": en sert kirilma " << String (k, 5) << ", sinuste " << String (clean, 5) << std::endl; check (k < clean * 2.5f, "mod gecisi kliksiz " + String (k, 5)); check (allocs == a0, "bellek ayrilmiyor");
        }
    }
}

//============================================================================== Sidechain alignment
void sideAlign()
{
    // A hit in the sidechain, a plain sine in the main sound. A Compressor behind a module with latency must catch the same moment as without the latency
    const int n = 96000, T = 48000; const auto in = sine (500, n, 0.4f); Sig side (n); for (int i = T; i < T + 9600; ++i) side.l[(size_t) i] = side.r[(size_t) i] = 0.9f * (float) std::sin (tau * 90 * (i - T) / 48000);
    auto comp = [] (Rack& r, int lane) { auto c = r.addInternal (lane, -1, "comp"); c->find ("sc")->setValue (1); c->find ("thr")->setValue (-40); c->find ("ratio")->setValue (20); c->find ("att")->setValue (0.1f); c->find ("rel")->setValue (60); return c; };
    auto eqLin = [] (Rack& r, int lane) { auto m = r.addInternal (lane, -1, "proeq"); m->find ("phase")->setValue (ProEq::linear); return m; };
    // Reduced to the clean sound: the Compressor's gain curve
    auto fall = [&] (const Sig& o, int L) { for (int i = T - 6000 + L; i < o.size() - 100; ++i) { float a = 0; for (int k = 0; k < 96; ++k) a = jmax (a, std::abs (o.l[(size_t) (i + k)])); if (a < 0.2f) return i - L - T; } return 99999; };

    struct Case { const char* name; std::function<void (Rack&)> build; int arrive = 2560; };      // arrive: latency of the sound that reaches the Compressor
    const Case cases[] {
        { "ayni lane'de Linear Phase EQ", [&] (Rack& r) { eqLin (r, 0); comp (r, 0); } },
        { "onceki lane'de Linear Phase EQ", [&] (Rack& r) { eqLin (r, 0); comp (r, 1); } },
        { "paralel lane'de Limiter", [&] (Rack& r) { eqLin (r, 0); r.lane (0).link = true; r.addInternal (1, -1, "limit")->find ("ceil")->setValue (0); comp (r, 2); } },
        { "Lin Phase crossover'dan sonra", [&] (Rack& r) { r.setBands (3); r.setLinearSplit (true); comp (r, 3); } },
        { "Mid lane'inde, onunde Linear Phase EQ", [&] (Rack& r) { r.setBands (kMidSide); eqLin (r, 0); comp (r, 0); } } };
    auto ref = make(); comp (ref->rack, 0); latency (*ref); const int t0 = fall (runSide (*ref, in, side, 512), 0); std::cout << "gecikmesiz: ducking vurustan " << t0 << " sample sonra" << std::endl; check (std::abs (t0) < 96, "referans " + String (t0));
    for (auto& c : cases)
    {
        auto p = make(); c.build (p->rack); latency (*p); const int L = p->getLatencySamples(); const auto a = runSide (*p, in, side, 512); const int t = fall (a, L), t2 = fall (runSide (*p, in, side, 77), L); p->rack.setSideAligned (false); latency (*p); const int L2 = p->getLatencySamples(), old = fall (runSide (*p, in, side, 512), L2);
        // Sample by sample: alignment equals delaying the sidechain by hand, bit for bit
        auto q = make(); c.build (q->rack); q->rack.setSideAligned (false); latency (*q); Sig late (n); for (int i = c.arrive; i < n; ++i) { late.l[(size_t) i] = side.l[(size_t) (i - c.arrive)]; late.r[(size_t) i] = side.r[(size_t) (i - c.arrive)]; } const int bad = unequal (a, runSide (*q, in, late, 512)); check (bad == 0, String (c.name) + ": elle geciktirilmis sidechain ile farkli sample " + String (bad));
        std::cout << "  " << c.name << ": PDC " << L << ", ducking " << t << " (blok 77: " << t2 << "), eski davranis " << old << std::endl; check (std::abs (t - t0) <= 48 && std::abs (t2 - t0) <= 48, String (c.name) + ": hizali " + String (t)); check (L == L2, "bildirilen gecikme degismiyor"); check (old < t0 - 40, "eski davranis erkendi " + String (old));
    }
    check (allocs == 0, "sidechain halkasi ses thread'inde bellek ayirmiyor " + String (allocs));


    // Old projects: those that listen to a sidechain open with the old behaviour, the others with the new one
    {
        auto old = [] (std::function<void (Rack&)> f) { auto p = make(); f (p->rack); auto t = p->rack.toTree (true); t.removeProperty ("sideAlign", nullptr); auto q = make(); q->rack.fromTree (t); return q->rack.sideAligned(); };
        check (! old ([&] (Rack& r) { eqLin (r, 0); comp (r, 0); }), "eski sidechain'li proje"); check (old ([] (Rack& r) { r.addInternal (0, -1, "comp"); r.addInternal (0, -1, "gate"); r.addInternal (0, -1, "ring"); }), "sidechain'i kapali eski proje"); check (! old ([] (Rack& r) { r.addInternal (0, -1, "ring")->find ("src")->setValue (3); }), "Ring Mod Sidechain");
        check (! old ([] (Rack& r) { auto c = r.addInternal (0, -1, "comp"); r.connect (Rack::macroSourceId (0), c->id, "sc", 1.0f); }), "makroyla acilan sidechain"); check (! old ([] (Rack& r) { auto c = r.addInternal (0, -1, "gate"); r.assignHostSlot (c->id, "sc"); }), "FL'den otomatlanan sidechain");
        auto p = make(); check (p->rack.sideAligned(), "yeni rack hizali"); p->rack.setSideAligned (false); p->rack.commit(); MemoryBlock mb; p->getStateInformation (mb); auto q = make(); q->setStateInformation (mb.getData(), (int) mb.getSize()); check (! q->rack.sideAligned(), "secim projede saklanir"); q->rack.clear(); check (q->rack.sideAligned(), "Init hizali");
    }
}

//============================================================================== Pro EQ: a band triggered by the sidechain
void proSide()
{
    const int n = 96000, T = 48000; const auto in = sine (1000, n, 0.25f); Sig kick (n), silent (n); for (int i = T; i < T + 24000; ++i) kick.l[(size_t) i] = kick.r[(size_t) i] = 0.5f * (float) std::sin (tau * 1000 * (i - T) / 48000);
    auto level = [] (const Sig& s, int from) { return dB (rms (s, from, from + 4800) * std::sqrt (2.0f) / 0.25f); }; int onset[3] {}, lat[3] {};
    for (int mode : { 0, 1, 2 })
    {
        One e ("proeq"); e.set ("phase", (float) mode); e.band (1, eq::bell, 1000, 0, 1); e.set ("b1_dyn", 1); e.set ("b1_thr", -30); e.set ("b1_range", -12); e.set ("b1_att", 1); e.set ("b1_rel", 40); e.set ("b1_ra", 0); e.set ("b1_ext", 1); e.sync(); const int L = lat[mode] = e.lat(); const auto o = runSide (*e.p, in, kick, 480);
        const float before = level (o, T - 9600 + L), during = level (o, T + 12000 + L), after = level (o, T + 24000 + 14400 + L); for (int i = T - 4800; i < n - 60; ++i) { float a = 0; for (int k = 0; k < 48; ++k) a = jmax (a, std::abs (o.l[(size_t) (i + k)])); if (a < 0.125f) { onset[mode] = i - T; break; } }
        std::cout << "sidechain mod " << mode << ": PDC " << L << ", once " << String (before, 2) << " dB, vurusta " << String (during, 2) << " dB, sonra " << String (after, 2) << " dB, -6 dB'ye inis " << onset[mode] << " sample" << std::endl;
        check (std::abs (before) < 0.05f && std::abs (during + 12) < 0.4f && std::abs (after) < 0.1f, "sidechain tetikliyor, mod " + String (mode)); check (mode == 2 || L == 0, "Zero/Natural gecikmesiz");
        // With a sidechain connected its own sound does not trigger it; without a signal it does not move
        const auto q = runSide (*e.p, sine (1000, n, 0.5f), silent, 480); check (std::abs (dB (rms (q, 60000, 64800) * std::sqrt (2.0f) / 0.5f)) < 0.05f, "sessiz sidechain, mod " + String (mode)); e.set ("b1_ext", 0); const auto w = runSide (*e.p, sine (1000, n, 0.5f), silent, 480); check (dB (rms (w, 60000, 64800) * std::sqrt (2.0f) / 0.5f) < -11, "Internal kendi sesiyle, mod " + String (mode));
    }
    check (onset[1] > 0 && onset[1] < 480 && std::abs (onset[2] - lat[2] - onset[1]) <= 64, "Linear Phase'te ayni ana denk geliyor " + String (onset[1]) + " / " + String (onset[2] - lat[2]));
    // A mono kick triggers a Side band too
    { One e ("proeq"); e.band (1, eq::bell, 1000, 0, 1, 1, ProEq::side); e.set ("b1_dyn", 1); e.set ("b1_thr", -30); e.set ("b1_range", -12); e.set ("b1_ext", 1); e.sync(); Sig anti = in; for (auto& x : anti.r) x = -x; const auto o = runSide (*e.p, anti, kick, 480); check (level (o, T + 12000) < -11, "mono kick Side bandini kisiyor " + String (level (o, T + 12000), 2)); }
    // Latency inside the rack + Linear Phase + sidechain together
    { One e (nullptr); auto lim = e.p->rack.addInternal (0, -1, "limit"); lim->find ("ceil")->setValue (0); auto m = e.p->rack.addInternal (0, -1, "proeq"); e.m = m; e.set ("phase", 2); e.band (1, eq::bell, 1000, 0, 1); e.set ("b1_dyn", 1); e.set ("b1_thr", -30); e.set ("b1_range", -12); e.set ("b1_att", 1); e.set ("b1_ext", 1); e.sync(); const auto o = runSide (*e.p, in, kick, 480); int t = 0; for (int i = T; i < n - 60; ++i) { float a = 0; for (int k = 0; k < 48; ++k) a = jmax (a, std::abs (o.l[(size_t) (i + k)])); if (a < 0.125f) { t = i - T - e.lat(); break; } } std::cout << "Limiter + Linear Phase + sidechain: inis " << t << " sample (gecikmesiz " << onset[1] << ")" << std::endl; check (std::abs (t - onset[1]) <= 64, "zincir hizali " + String (t)); }
    check (allocs == 0, "bellek ayrilmiyor");
}
