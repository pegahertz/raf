// v2.3 UI: Delta buttons, X/Y Pad, oscilloscope, scrolling graphs, Pitch Tracker card. The mouse is sent to a real window
#include "UiKit.h"
#include "LiveViews.h"

void round1Ui()
{
    auto p = make(); auto& r = p->rack; auto comp = r.addInternal (0, -1, "comp"); auto lim = r.addInternal (1, -1, "limit"); comp->find ("thr")->setValue (-24); lim->find ("ceil")->setValue (-6); r.changed(); r.resetHistory();
    Desk d (*p); Tape t (*p); auto& raf = d.raf();
    auto barButton = [&] (IconButton::Kind k) -> IconButton* { std::vector<IconButton*> v; collect<IconButton> (raf, v); for (auto* b : v) if (b->kind == k && b->getParentComponent() == &raf) return b; return nullptr; };

    // --- Delta: card button, warning in the top bar, closing all with one click
    {
        auto* c = cardOf (d, comp.get()); auto* b = iconIn (*c, IconButton::delta); check (b != nullptr, "kartta Delta dugmesi var"); const auto before = pictureOf (*c); d.click (d.mid (*b)); t.go (4, beat); check (comp->delta, "kart dugmesi Delta'yi acti"); check (b->getToggleState(), "dugme yanik");
        const auto after = pictureOf (*c); int changed = 0; for (int y = 0; y < after.getHeight(); ++y) for (int x : { 1, after.getWidth() - 2 }) if (after.getPixelAt (x, y) != before.getPixelAt (x, y)) ++changed; check (changed > after.getHeight(), "kartin cercevesi vurgulandi");
        auto note = [&]() -> TextButton* { for (auto* x : d.all<TextButton>()) if (x->getButtonText().contains ("Delta") && x->getParentComponent() == &raf) return x; return nullptr; }; auto* n = note(); check (n != nullptr && n->getButtonText().contains ("Delta"), "ust barda uyari: " + (n ? n->getButtonText() : String ("yok"))); say ("Delta uyarisi: \"" + (n ? n->getButtonText() : String()) + "\"");
        auto* all = barButton (IconButton::delta); d.click (d.mid (*all)); pump (60); check (r.delta, "genel Delta acildi"); n = note(); check (n != nullptr && n->getButtonText().startsWith ("2"), "uyari ikisini de sayiyor"); if (n) d.click (d.mid (*n)); pump (60); check (! r.delta && ! comp->delta && note() == nullptr, "uyariya tiklamak hepsini kapatti"); check (! r.canUndo(), "Delta geri alma adimi olusturmaz");
        r.changed(); auto* large = r.addInternal (2, -1, "proeq").get(); r.commit(); pump (60); raf.toggleEditor (large); pump (60); auto* e = raf.getEditor(); auto* eb = e ? iconIn (*e, IconButton::delta) : nullptr; check (eb != nullptr, "buyuk EQ ekraninda da Delta var"); if (eb) { d.click (d.mid (*eb)); check (large->delta, "buyuk ekrandaki dugme calisiyor"); large->delta = false; } raf.closeEditor(); r.removeModule (large->id); r.commit(); r.resetHistory(); pump (60);
    }

    // --- X/Y Pad: opens with one click; a drag writes both Macros to FL as gestures and is a single undo step
    {
        auto* b = barButton (IconButton::pad); check (raf.getDock().pad == nullptr, "pad kapali baslar"); d.click (d.mid (*b)); pump (60); auto* pad = raf.getDock().pad.get(); check (pad != nullptr && pad->isShowing(), "pad acildi"); if (pad == nullptr) return;
        auto *mx = r.macros->params[0].get(), *my = r.macros->params[1].get(); mx->setBase (0.2f); my->setBase (0.3f); r.commit(); r.resetHistory(); pump (60);
        const auto f = pad->field(); auto at = [&] (float x, float y) { return d.at (*pad, { f.getX() + f.getWidth() * x, f.getBottom() - f.getHeight() * y }); }; PadLog log (*p); d.drag (at (0.5f, 0.5f), at (0.9f, 0.75f)); pump (40);
        check (std::abs (mx->base - 0.9f) < 0.02f && std::abs (my->base - 0.75f) < 0.02f, "X ve Y Macro 1 / 2'yi surdu: " + String (mx->base.load(), 3) + " / " + String (my->base.load(), 3)); check (log.begins == 2 && log.ends == 2, "iki parametre icin birer jest: " + String (log.begins) + " / " + String (log.ends)); check (log.which.size() == 2 && log.moves >= 12, "host yalnizca iki parametre gordu: " + String ((int) log.which.size()) + ", " + String (log.moves) + " deger");
        const auto& all = p->getParameters(); StringArray names; for (int i : log.which) names.add (all[i]->getName (40)); say ("X/Y Pad surukleme: host " + String (log.begins) + " jest, " + String (log.moves) + " deger, parametreler: " + names.joinIntoString (", ")); int same = 0; for (int i : log.which) if (std::abs (all[i]->getValue() - mx->base) < 1.0e-4f || std::abs (all[i]->getValue() - my->base) < 1.0e-4f) ++same; check (same == 2, "host degerleri ekrandakiyle ayni");
        check (r.canUndo(), "geri alinabilir"); r.undo(); pump (60); check (std::abs (r.macros->params[0]->base - 0.2f) < 1.0e-3f && std::abs (r.macros->params[1]->base - 0.3f) < 1.0e-3f, "tek geri alma ikisini birden dondurdu"); check (! r.canUndo(), "surukleme tek adimdi"); r.redo(); pump (60);
        pad = raf.getDock().pad.get(); log.clear(); pad->assign (false, 4); pump (60); d.drag (at (0.5f, 0.5f), at (0.1f, 0.6f)); check (std::abs (r.macros->params[4]->base - 0.1f) < 0.02f && std::abs (r.macros->params[0]->base - 0.9f) < 0.02f, "X ekseni Macro 5'e tasindi"); pad->assign (true, 4); check (p->padY == 4 && p->padX == 1, "ayni Macro iki eksene verilmez, yer degisir");
        MemoryBlock mb; p->getStateInformation (mb); RafProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize()); check (q.showPad && ! q.showScope && q.padX == 1 && q.padY == 4, "pad ayari projeyle saklanir"); p->padX = 0; p->padY = 1;
        d.click (d.mid (*b)); pump (60); check (raf.getDock().pad == nullptr && ! raf.getDock().isVisible(), "ikinci tik kapatti");
    }

    // --- Oscilloscope: the ring is not fed while closed; pitch lock, beat lock, correlation
    {
        const auto idle = r.scope.written(); t.go (40, beat, 0); check (r.scope.written() == idle, "kapaliyken osiloskop halkasina hic yazilmaz"); auto* b = barButton (IconButton::scope); d.click (d.mid (*b)); pump (60); auto* s = raf.getDock().scope.get(); check (s != nullptr && s->isShowing(), "osiloskop acildi"); if (s == nullptr) return;
        r.lane (0).modules[0]->bypass = true; r.lane (1).modules[0]->bypass = true; const int top = 20, bottom = s->getHeight() - 15;
        for (double hz : { 46.25, 110.0, 441.0 })
        {
            auto v = [hz] (int64 i, double, float& l, float& q) { l = q = 0.4f * saw (i, hz) + 0.2f * tone (i, hz * 2); }; t.go (90, v); const float read = s->hertz(); auto a = pictureOf (*s); int worst = 0; double mean = 0; for (int k = 0; k < 5; ++k) { t.go (3 + k * 2, v); const auto c = pictureOf (*s); int off = 0; for (int x = 2; x < a.getWidth() - 2; ++x) off += std::abs (inked (a, x, top, bottom, col::macro) - inked (c, x, top, bottom, col::macro)) > 6 ? 1 : 0; worst = jmax (worst, off); mean += off; }
            check (std::abs (1200 * std::log2 (read / hz)) < 10, "osiloskop perdeyi buldu: " + String (read, 2)); check (worst < a.getWidth() / 25, "dalga sabit duruyor, " + String (hz, 1) + " Hz: " + String (worst) + " sutun kaydi"); say ("Pitch Lock " + String (hz, 2) + " Hz: okunan " + String (read, 2) + " Hz, 5 karede en cok " + String (worst) + "/" + String (a.getWidth()) + " sutun degisti");
        }
        auto corr = [&] (auto&& f) { t.go (200, f, 5); return s->correlation(); }; const float same = corr ([] (int64 i, double, float& l, float& q) { l = q = 0.4f * tone (i, 200); }), flip = corr ([] (int64 i, double, float& l, float& q) { l = 0.4f * tone (i, 200); q = -l; }), wide = corr ([] (int64, double, float& l, float& q) { static Random rnd (9); l = rnd.nextFloat() - 0.5f; q = rnd.nextFloat() - 0.5f; }), quad = corr ([] (int64 i, double, float& l, float& q) { l = 0.4f * tone (i, 200); q = 0.4f * tone (i + 60, 200); });
        check (same > 0.99f && flip < -0.99f && std::abs (wide) < 0.12f && std::abs (quad) < 0.05f, "korelasyon: " + String (same, 2) + " " + String (flip, 2) + " " + String (wide, 2) + " " + String (quad, 2)); say ("korelasyon: mono " + String (same, 2) + ", ters faz " + String (flip, 2) + ", bagimsiz gurultu " + String (wide, 2) + ", 90 derece " + String (quad, 2));
        // 1/4: the short sound in the middle of a beat always shows in the same place
        for (int mode : { 1, 2, 3 })
        {
            static const char* const names[] { "", "1/4", "1/2", "1 Bar" }; for (auto* x : d.all<TextButton>()) if (x->getParentComponent() == s && x->getButtonText() == names[mode]) d.click (d.mid (*x)); check (p->scopeMode == mode, String ("mod dugmesi ") + names[mode]); const double span = mode == 1 ? 1 : mode == 2 ? 2 : 4;
            t.go (mode == 3 ? 400 : 200, [span] (int64 i, double ppq, float& l, float& q) { const double u = ppq / span - std::floor (ppq / span); l = q = u > 0.5 && u < 0.6 ? 0.7f * tone (i, 900) : 0.0f; }, 4);
            const auto im = pictureOf (*s); int first = -1, last = -1; for (int x = 0; x < im.getWidth(); ++x) if (inked (im, x, top, bottom, col::macro) > 12) { if (first < 0) first = x; last = x; } const float a = (float) first / (float) im.getWidth(), e = (float) last / (float) im.getWidth(); check (std::abs (a - 0.5f) < 0.015f && std::abs (e - 0.6f) < 0.015f, String (names[mode]) + " vurusa kilitli: " + String (a, 3) + " - " + String (e, 3)); say (String ("Tempo Sync ") + names[mode] + ": 0.500-0.600 arasi ses ekranda " + String (a, 3) + "-" + String (e, 3));
        }
        // Next to it the clipping graph appears when protection is on
        r.master->find ("prot")->setValue (2); r.changed(); t.go (120, [] (int64 i, double ppq, float& l, float& q) { beat (i, ppq, l, q); l *= 2.2f; q *= 2.2f; }); auto* g = raf.getDock().clip.get(); check (g != nullptr && g->isShowing() && g->reading() > 1, "TP Limit grafigi kismayi gosteriyor: " + String (g ? g->reading() : 0.0f, 1) + " dB"); r.master->find ("prot")->setValue (0); r.changed(); t.go (8, beat); check (raf.getDock().clip == nullptr, "koruma kapaninca grafik de kalkar");
        check (allocs == 0, "olcumler ses thread'inde bellek ayirmiyor"); MemoryBlock mb; p->getStateInformation (mb); RafProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize()); check (q.showScope && q.scopeMode == 3, "osiloskop ayari saklanir"); d.click (d.mid (*b)); pump (60); t.go (40, beat, 0); const auto off = r.scope.written(); t.go (40, beat, 0); check (r.scope.written() == off, "kapaninca besleme durdu"); r.lane (0).modules[0]->bypass = false; r.lane (1).modules[0]->bypass = false;
    }

    // --- Scrolling graphs: the threshold / ceiling line can be dragged, readings are right, not fed while hidden
    {
        r.resetHistory(); auto graph = [&] (Module* m) { auto* c = cardOf (d, m); return c ? only<RollGraph> (*c) : nullptr; };
        struct Job { Module* m; const char* id; float to; }; for (auto [m, id, to] : { Job { comp.get(), "thr", -36.0f }, Job { lim.get(), "ceil", -4.0f } })
        {
            if (m == lim.get()) { comp->bypass = true; lim->find ("gain")->setValue (9); r.commit(); pump (60); }
            auto* g = graph (m); check (g != nullptr, String (id) + " grafigi kartta"); if (g == nullptr) continue; t.go (150, beat); check (g->reading() > 1 && g->reading() < 40, String (id) + " kisma okumasi " + String (g->reading(), 1) + " dB"); const auto was = m->find (id)->def.toValue (m->find (id)->base);
            const float y0 = g->lineY(); m->find (id)->setValue (to); const float y1 = g->lineY(); m->find (id)->setValue (was); r.commit(); r.resetHistory(); pump (60); PadLog log (*p); const float x = (float) g->getWidth() * 0.5f; d.drag (d.at (*g, { x, y0 }), d.at (*g, { x, y1 })); const float now = m->find (id)->def.toValue (m->find (id)->base);
            check (std::abs (now - to) < 0.6f, String (id) + " cizgisi suruklendi: " + String (now, 1) + " dB"); check (r.canUndo(), "surukleme geri alinir"); r.undo(); pump (60); check (std::abs (m->find (id)->def.toValue (m->find (id)->base) - was) < 0.05f && ! r.canUndo(), "tek adimda geri alindi"); say (String (id) + " cizgisi: " + String (was, 1) + " -> " + String (now, 1) + " dB, kisma okumasi " + String (g->reading(), 1) + " dB");
        }
        comp->bypass = false; auto* tap = comp->live(); comp->collapsed = true; r.commit(); pump (100); t.go (40, beat, 0); const auto off = tap->written(); t.go (60, beat, 0); check (tap->written() == off, "kart katlaninca grafik verisi yazilmaz"); comp->collapsed = false; r.commit(); pump (100); t.go (20, beat); check (tap->written() > off, "acilinca yeniden baslar"); check (allocs == 0, "ses thread'inde bellek ayrilmadi");
    }

    // --- Pitch Tracker card: shows the note even when not connected, does not run once the card is closed
    {
        auto m = r.addModulator ("pitch"); r.commit(); pump (100); auto* tr = dynamic_cast<PitchTracker*> (m.get()); struct Note { double hz; const char* name; }; for (auto [hz, name] : { Note { 46.249, "F#1" }, Note { 440.0, "A4" }, Note { 130.813, "C3" } }) { t.go (60, [hz] (int64 i, double, float& l, float& q) { l = q = 0.3f * saw (i, hz); }); const auto got = PitchTracker::noteName (tr->noteUi); check (got == name && ! tr->holdUi, String ("kartta ") + name + ": " + got); say ("Pitch Tracker karti " + String (hz, 2) + " Hz: " + got); }
        t.go (60, [] (int64, double, float& l, float& q) { l = q = 0; }); check (tr->holdUi && PitchTracker::noteName (tr->noteUi) == "C3", "sessizlikte son nota tutulur ve soluk yazilir"); check (d.knob (m.get(), "conf") != nullptr && d.knob (m.get(), "min") != nullptr && d.knob (m.get(), "src") != nullptr, "Confidence, Range ve Source kartta");
        // A source dropped on a modulator knob: the ring is drawn
        auto lfo = r.addModulator ("lfo"); r.commit(); pump (100); if (auto* k = d.knob (lfo.get(), "depth")) { const auto bare = pictureOf (*k); r.connect (m->id, lfo->id, "depth", -0.4f); r.commit(); pump (100); k = d.knob (lfo.get(), "depth"); const auto ring = pictureOf (*k); int n = 0; for (int y = 0; y < ring.getHeight(); ++y) for (int x = 0; x < ring.getWidth(); ++x) if (ring.getPixelAt (x, y) != bare.getPixelAt (x, y)) ++n; check (n > 60, "modulator knob'unda modulasyon yayi: " + String (n) + " piksel"); } else check (false, "LFO Depth knob'u kartta");
    }
}

//==============================================================================
// CPU share of the live screens. Scenes open one after another in the same window; the difference is the cost of that screen alone (percent of one core)
void liveCost()
{
    auto cpu = [] { static const double hz = [] { const double t0 = Time::getMillisecondCounterHiRes(); const auto a = __rdtsc(); while (Time::getMillisecondCounterHiRes() - t0 < 100) {} return (double) (__rdtsc() - a) / ((Time::getMillisecondCounterHiRes() - t0) * 0.001); }(); ULONG64 c = 0; QueryProcessCycleTime (GetCurrentProcess(), &c); return (double) c / hz; };
    auto p = make(); auto& r = p->rack; auto comp = r.addInternal (0, -1, "comp"); auto drive = r.addInternal (0, -1, "dist"); auto lim = r.addInternal (1, -1, "limit"); r.addInternal (2, -1, "reverb"); comp->find ("thr")->setValue (-30); lim->find ("gain")->setValue (6); lim->find ("ceil")->setValue (-6); auto lfo = r.addModulator ("lfo"); r.connect (lfo->id, drive->id, "drive", 0.3f); r.changed();
    Desk d (*p); SetWindowPos ((HWND) d.ed->getWindowHandle(), HWND_TOPMOST, GetSystemMetrics (SM_XVIRTUALSCREEN) + 60, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); Tape t (*p); auto& raf = d.raf();
    struct Scene { const char* name; int base; bool comp, lim, pad; int scope; bool guard; double sum = 0; std::vector<double> each {}; }; std::vector<Scene> cs { { "hepsi kapali", -1, false, false, false, -1, false }, { "Compressor grafigi", 0, true, false, false, -1, false }, { "Limiter grafigi", 0, false, true, false, -1, false }, { "X/Y Pad", 0, false, false, true, -1, false }, { "Osiloskop, Pitch", 0, false, false, false, 0, false }, { "Osiloskop, 1/4", 0, false, false, false, 1, false }, { "TP Limit, ekran yok", -1, false, false, false, -1, true }, { "TP Limit + osiloskop", 6, false, false, false, 1, true } };
    std::vector<float> wl (48000 * 4), wr (wl.size()); for (size_t i = 0; i < wl.size(); ++i) beat ((int64) i, (double) i / 48000 * hostBpm / 60, wl[i], wr[i]); auto sound = [&] (int64 i, double, float& l, float& q) { l = wl[(size_t) (i % (int64) wl.size())]; q = wr[(size_t) (i % (int64) wr.size())]; };
    const int rounds = 5; for (int n = 0; n < rounds; ++n) for (auto& s : cs)
    {
        comp->collapsed = ! s.comp; lim->collapsed = ! s.lim; r.master->find ("prot")->setValue (s.guard ? 2.0f : 0.0f); p->scopeMode = jmax (0, s.scope); r.commit(); raf.setPad (s.pad); raf.setScope (false); if (s.scope >= 0) raf.setScope (true); pump (150); for (int k = 0; k < 20; ++k) t.go (1, sound, 5);
        const double t0 = Time::getMillisecondCounterHiRes(), c0 = cpu(); int o = 0; while (Time::getMillisecondCounterHiRes() - t0 < 1250) { while (o * 512 / 48.0 < Time::getMillisecondCounterHiRes() - t0) { t.go (1, sound, 0); ++o; } pump (4); } s.each.push_back ((cpu() - c0) / ((Time::getMillisecondCounterHiRes() - t0) * 0.001) * 100); s.sum += s.each.back() / rounds;
    }
    for (auto& s : cs) { double more = 0; if (s.base >= 0) { std::vector<double> v; for (size_t i = 0; i < s.each.size(); ++i) v.push_back (s.each[i] - cs[(size_t) s.base].each[i]); std::sort (v.begin(), v.end()); more = v[v.size() / 2]; } /* median of the differences within a round: a momentary load from another program must not move the result */ say (String (s.name).paddedRight (' ', 24) + "CPU %" + String (s.sum, 2) + (s.base < 0 ? String() : "   payi %" + String (more, 2))); if (s.base >= 0) check (more < 1.5, String ("canli ekran yuku: ") + s.name + " %" + String (more, 2)); } check (allocs == 0, "ses thread'inde bellek ayrilmadi");
}

//==============================================================================
void round1Shots (const String& dir)
{
    File out (dir); out.createDirectory();
    auto shot = [&] (RafProcessor& p, const String& name, int w, int h, float zoom = 1.0f, std::function<juce::Rectangle<int> (RafEditor&)> crop = {}, std::function<void (RafEditor&)> also = {})
    {
        (p.uiCompact ? p.uiCompactW : p.uiWidth) = w; (p.uiCompact ? p.uiCompactH : p.uiHeight) = h; std::unique_ptr<AudioProcessorEditor> ed (p.createEditorAndMakeActive()); ed->addToDesktop (0); ed->setVisible (true); SetWindowPos ((HWND) ed->getWindowHandle(), HWND_TOPMOST, GetSystemMetrics (SM_XVIRTUALSCREEN) + GetSystemMetrics (SM_CXVIRTUALSCREEN) + 200, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); auto& r = *dynamic_cast<RafEditor*> (ed.get()); { Tape t (p); for (int i = 0; i < 190; ++i) { t.go (3, beat, 0); dynamic_cast<Timer*> (ed.get())->timerCallback(); } } if (also) also (r); r.repaint();
        const auto im = ed->createComponentSnapshot (crop ? crop (r) : ed->getLocalBounds(), true, zoom); File f = out.getChildFile (name + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); p.editorBeingDeleted (ed.get()); check (im.isValid(), name);
    };
    auto p = make(); auto& r = p->rack; auto drive = r.addInternal (0, -1, "dist"); auto comp = r.addInternal (0, -1, "comp"); comp->find ("mode")->setValue (1); comp->find ("thr")->setValue (-26); comp->find ("hpf")->setValue (90); auto filter = r.addInternal (1, -1, "filter"); auto lim = r.addInternal (1, -1, "limit"); lim->find ("gain")->setValue (5); lim->find ("ceil")->setValue (-6); auto eq = r.addInternal (2, -1, "proeq"); r.addInternal (2, -1, "reverb"); r.master->find ("prot")->setValue (2);
    auto tr = r.addModulator ("pitch"); auto lfo = r.addModulator ("lfo"); auto fol = r.addModulator ("follow"); r.connect (tr->id, filter->id, "cut", 0.6f); if (fol != nullptr) { r.connect (fol->id, lfo->id, "depth", 0.5f); r.connect (lfo->id, fol->id, "depth", -0.25f); r.connect (fol->id, drive->id, "drive", 0.3f); } r.connect (lfo->id, filter->id, "res", 0.2f); r.connect (Rack::macroSourceId (0), drive->id, "drive", 0.4f); r.connect (Rack::macroSourceId (1), filter->id, "cut", 0.3f); r.macros->params[0]->setBase (0.64f); r.macros->params[1]->setBase (0.38f); r.macroNames[0] = "Grit"; r.macroNames[1] = "Tone"; r.changed(); r.resetHistory();
    auto area = [] (RafEditor& e, Component* c, int pad) { return e.getLocalArea (c, c->getLocalBounds()).expanded (pad).getIntersection (e.getLocalBounds()); }; auto card = [&] (Module::Ptr m) { return [m, area] (RafEditor& e) { std::vector<ModuleCard*> v; collect<ModuleCard> (e, v); for (auto* c : v) if (c->module == m) return area (e, c, 4); return e.getLocalBounds(); }; };
    p->showPad = p->showScope = true; p->scopeMode = 1; shot (*p, "tur1-genel", 1280, 860); p->scopeMode = 0; shot (*p, "tur1-dar", 1080, 640);
    shot (*p, "tur1-dock", 1280, 860, 2.0f, [area] (RafEditor& e) { return area (e, &e.getDock(), 4); }); p->showPad = p->showScope = false; drive->bypass = true; comp->find ("att")->setValue (12); shot (*p, "tur1-compressor", 1280, 860, 2.5f, card (comp)); comp->bypass = true; lim->find ("gain")->setValue (2); shot (*p, "tur1-limiter", 1280, 860, 2.5f, card (lim)); drive->bypass = comp->bypass = false; lim->find ("gain")->setValue (5);
    shot (*p, "tur1-moduller", 1280, 860, 2.0f, [area] (RafEditor& e) { std::vector<ModStrip*> v; collect<ModStrip> (e, v); return area (e, v[0], 2); }); comp->delta = true; shot (*p, "tur1-delta", 1280, 860); shot (*p, "tur1-delta-dar", 1080, 640); r.delta = true; p->uiCompact = p->showPad = p->showScope = true; shot (*p, "tur1-compact", 1200, 360); r.delta = false; comp->delta = false; shot (*p, "tur1-compact-dar", 980, 330); p->uiCompact = false;
    const File lt = flLightTheme(); if (lt.existsAsFile()) { SharedResourcePointer<ThemeManager> tm; tm->set (ThemeManager::fromFile, lt); comp->delta = true; shot (*p, "tur1-acik-tema", 1280, 860); tm->set (ThemeManager::rafDark); }
}
