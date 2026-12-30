// v2.2 UI: Mid/Side button, Pro EQ's threshold meter, solo shortcuts, note names, spectrum tilt and the knobs' modulation arcs
#include "ProEqView.h"
#include "UiBench.h"

void phase3Mouse()
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto c = r.addInternal (1, -1, "comp"); auto& q = dynamic_cast<ProEq&> (*m); r.resetHistory(); Desk d (*p); auto within = [] (float a, float b, float tol) { return std::abs (a - b) <= tol; };
    auto button = [&] (const String& s) -> TextButton* { for (auto* b : d.all<TextButton>()) if (b->getButtonText() == s) return b; return nullptr; };

    //------------------------------------------------------------ Mid/Side
    if (auto* b = button ("Mid/Side")) d.click (d.mid (*b)); else check (false, "Mid/Side dugmesi"); pump (80); check (r.getBands() == kMidSide && d.all<SplitBar>().empty() && d.all<LaneView>().size() >= 2, "Mid/Side modu, crossover seridi yok"); r.undo(); pump (80); check (r.getBands() == 0, "geri alinabiliyor"); r.redo(); pump (80); check (r.getBands() == kMidSide, "yinele");
    if (auto* b = button ("Multiband")) d.click (d.mid (*b)); pump (80); check (r.getBands() == 3 && d.all<SplitBar>().size() == 1, "Multiband'e gecis"); if (auto* b = button ("Mid/Side")) d.click (d.mid (*b)); pump (80); check (r.getBands() == kMidSide, "Multiband'den Mid/Side'a"); if (auto* b = button ("Lanes")) d.click (d.mid (*b)); pump (80); check (r.getBands() == 0, "Lanes'e donus");

    //------------------------------------------------------------ Pro EQ
    check (EqGraph::noteText (440) == "A4" && EqGraph::noteText (220) == "A3" && EqGraph::noteText (261.63f) == "C4" && EqGraph::noteText (55) == "A1" && EqGraph::noteText (1000) == "B5 +21c" && EqGraph::noteText (27.5f) == "A0", "nota adlari " + EqGraph::noteText (1000));
    d.raf().toggleEditor (&q); pump (120); auto* e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); check (e != nullptr, "buyuk duzenleyici"); if (e == nullptr) return; auto& g = e->graph; const int b = g.addBand (eq::bell, 220, 4); r.commit(); check (g.readout (b).contains ("220 Hz") && g.readout (b).contains ("A3") && g.readout (b).contains ("+4.0 dB") && g.readout (b).contains ("Q "), "okuma: " + g.readout (b));
    q.param (b, ProEq::dyn).setBase (1); q.param (b, ProEq::thr).setValue (-30); q.param (b, ProEq::range).setValue (-9); r.commit(); pump (100); check (d.knob (&q, "b1_ext") != nullptr, "Trigger kontrolu");
    {   // The threshold is dragged on the meter in the graph and is a single undo step
        const auto bar = g.thresholdBar(); auto on = [&] (float db) { return d.at (g, { bar.getCentreX(), g.thresholdY (db) }); }; d.drag (on (-30), on (-45)); check (within (q.base (b, ProEq::thr), -45, 0.6f), "esik suruklendi " + String (q.base (b, ProEq::thr), 1)); r.undo(); pump (80); check (within (q.base (b, ProEq::thr), -30, 0.1f), "esik tek adimda geri " + String (q.base (b, ProEq::thr), 1)); r.redo(); pump (80); e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); check (e != nullptr, "duzenleyici acik"); if (e == nullptr) return;
        d.drag (on (-45), on (-200)); check (q.base (b, ProEq::thr) <= -59.5f && q.bandOn (b), "alt sinir"); q.param (b, ProEq::thr).setValue (-45); r.commit();
    }
    {   // Solo: the S key and holding with Alt
        q.selected = b; d.raf().keyPressed (KeyPress ('s', ModifierKeys(), 's')); check (q.solo == b, "S: solo"); d.raf().keyPressed (KeyPress ('s', ModifierKeys(), 's')); check (q.solo == -1, "S: kapali"); check (! d.raf().keyPressed (KeyPress ('s', ModifierKeys::ctrlModifier, 0)) && q.solo == -1, "Ctrl+S bize ait degil");
        const auto a = d.at (g, g.node (b)); const auto old = ModifierKeys::currentModifiers; const int L = ModifierKeys::leftButtonModifier; d.send (a, 0); ModifierKeys::currentModifiers = ModifierKeys (ModifierKeys::altModifier); d.send (a, L | ModifierKeys::altModifier); const int during = q.solo; d.send (a.translated (30, 0), L | ModifierKeys::altModifier); const float moved = q.base (b, ProEq::freq); d.send (a.translated (30, 0), ModifierKeys::altModifier); ModifierKeys::currentModifiers = old.withoutMouseButtons(); d.clock += 700; pump (40); check (during == b && q.solo == -1 && moved > 230, "Alt + surukle: basili tuttukca dinler " + String (during) + " " + String (moved)); q.param (b, ProEq::freq).setValue (220); r.commit();
        d.raf().toggleEditor (&q); pump (80); d.raf().keyPressed (KeyPress ('s', ModifierKeys(), 's')); check (q.solo == -1, "duzenleyici kapaliyken S'ye dokunulmaz"); d.raf().toggleEditor (&q); pump (100); e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); if (e == nullptr) { check (false, "duzenleyici"); return; }
    }
    auto& w = e->graph; auto choose = [&] (PopupMenu pm, const String& s) { auto* i = itemOf (pm, s); check (i != nullptr && i->action != nullptr, "menude " + s); if (i && i->action) i->action(); pump (60); };
    choose (w.bandMenu (b), "Trigger from sidechain"); check (q.base (b, ProEq::ext) > 0.5f, "menuden sidechain"); choose (w.bandMenu (b), "Trigger from sidechain"); check (q.base (b, ProEq::ext) < 0.5f, "Internal'a donus");
    // Tilt: at 4.5 dB/oct the highs of the same sound show higher than flat
    play (*p, 60, 1, true); const float x = w.xOf (8000), steep = w.specLevel (x, true), mid4 = w.specLevel (w.xOf (1000), true); choose (w.spectrumMenu(), "Tilt: flat"); play (*p, 60, 1, true); const float flat = w.specLevel (x, true); check (q.tilt == 0 && steep - flat > 0.08f && steep - flat < 0.22f && within (w.specLevel (w.xOf (1000), true), mid4, 0.05f), "egim: 8 kHz " + String (steep, 2) + " -> " + String (flat, 2) + " (beklenen fark 0.15)");
    choose (w.spectrumMenu(), "Pre (input)"); play (*p, 80, 1, true); check (q.analyzer == 3 && w.specLevel (w.xOf (110), false) > 0.3f, "yalnizca Pre"); { MemoryBlock mb; p->getStateInformation (mb); auto z = make(); z->setStateInformation (mb.getData(), (int) mb.getSize()); auto* zq = dynamic_cast<ProEq*> (z->rack.lane (0).modules[0].get()); check (zq != nullptr && zq->tilt == 0 && zq->analyzer == 3, "spektrum ayarlari projede saklanir"); } choose (w.spectrumMenu(), "Pre + Post"); choose (w.spectrumMenu(), "Tilt: 4.5 dB/oct");
    check (EqGraph::channelColour (ProEq::mid) != EqGraph::channelColour (ProEq::side) && EqGraph::channelColour (ProEq::left) != EqGraph::channelColour (ProEq::right), "kanal renkleri");
    d.raf().toggleEditor (&q); pump (80);

    //------------------------------------------------------------ old project: alignment is switched on from the card menu
    auto hasItem = [&] (Module* m2) { for (auto* k : d.all<ModuleCard>()) if (k->module.get() == m2) { auto pm = k->menu(); auto* i = itemOf (pm, "Align sidechain timing (made before v2.2)"); return std::make_pair (i != nullptr, i != nullptr ? i->action : std::function<void()>()); } return std::make_pair (false, std::function<void()>()); };
    check (c->canHearSide() && ! hasItem (c.get()).first, "yeni projede hizalama onerilmez"); r.setSideAligned (false); r.commit(); pump (60); auto on = hasItem (c.get()); check (on.first && on.second != nullptr, "eski projede menude"); if (on.second) { on.second(); pump (60); check (r.sideAligned() && ! hasItem (c.get()).first, "bir kez acilinca kaybolur"); r.undo(); check (! r.sideAligned(), "geri alinabilir"); r.redo(); }

    //------------------------------------------------------------ modulation arcs of a knob: direction and several connections
    {
        auto g2 = r.addInternal (1, -1, "filter"); g2->find ("res")->setBase (0.5f); r.macros->params[0]->setBase (0); pump (100);
        auto count = [&] (Colour want) { int left = 0, right = 0; if (auto* k = d.knob (g2.get(), "res")) { pump (60); const auto im = k->createComponentSnapshot (k->getLocalBounds().withHeight (48), true, 2.0f); const int cx = im.getWidth() / 2; for (int y = 0; y < im.getHeight(); ++y) for (int x = 0; x < im.getWidth() * 3 / 4; ++x) { const auto px = im.getPixelAt (x, y); if (std::abs (px.getHue() - want.getHue()) < 0.04f && px.getSaturation() > 0.35f && px.getBrightness() > 0.35f) (x < cx - 8 ? left : x > cx + 8 ? right : left) += x >= cx - 8 && x <= cx + 8 ? 0 : 1; } } return std::make_pair (left, right); };
        const auto src = Rack::macroSourceId (0); const auto kc = col::source (r, src); r.connect (src, g2->id, "res", 0.35f); r.commit(); pump (80); const auto plus = count (kc); if (auto cn = r.findConnection (src, g2->id, "res")) cn->amount = -0.35f; r.commit(); pump (80); const auto minus = count (kc);
        std::cout << "yay pikselleri (sol/sag): arti " << plus.first << "/" << plus.second << ", eksi " << minus.first << "/" << minus.second << std::endl; check (plus.second > 40 && plus.second > 5 * plus.first && minus.first > 40 && minus.first > 5 * minus.second, "arti saga, eksi sola");
    }
}

//============================================================================== screenshots
void phase3Shots (const String& dir)
{
    File out (dir); out.createDirectory();
    auto shot = [&] (RafProcessor& p, const String& name, int w, int h, Module* open = nullptr, std::function<void (RafEditor&)> also = {}, float zoom = 1.0f, juce::Rectangle<int> crop = {})
    {
        (p.uiCompact ? p.uiCompactW : p.uiWidth) = w; (p.uiCompact ? p.uiCompactH : p.uiHeight) = h; std::unique_ptr<AudioProcessorEditor> ed (p.createEditorAndMakeActive()); auto& r = *dynamic_cast<RafEditor*> (ed.get()); if (open != nullptr) r.toggleEditor (open); for (int i = 0; i < 16; ++i) { if (also) also (r); play (p, 4, 1); dynamic_cast<Timer*> (ed.get())->timerCallback(); }
        const auto im = ed->createComponentSnapshot (crop.isEmpty() ? ed->getLocalBounds() : crop, true, zoom); File f = out.getChildFile (name + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); p.editorBeingDeleted (ed.get()); check (im.isValid(), name);
    };
    auto p = make(); auto& r = p->rack; auto drive = r.addInternal (0, -1, "dist"); drive->find ("ag")->setBase (1); auto m = r.addInternal (0, -1, "proeq"); r.addInternal (1, -1, "reverb"); auto f = r.addInternal (2, -1, "filter"); auto& q = dynamic_cast<ProEq&> (*m);
    auto band = [&] (int b, int type, float hz, float g, float Q, int chan = 0) { auto s = [&] (int k, float v) { q.param (b, k).setValue (v); }; s (ProEq::type, (float) type); s (ProEq::freq, hz); s (ProEq::gain, g); s (ProEq::q, Q); s (ProEq::chan, (float) chan); s (ProEq::on, 1); };
    band (0, eq::lowCut, 32, 0, 0.8f, ProEq::side); band (1, eq::bell, 220, -3, 1.6f, ProEq::mid); band (2, eq::bell, 1100, 2, 1.2f); band (3, eq::bell, 2600, 5, 1.4f); band (4, eq::highShelf, 8500, 4, 0.7f, ProEq::side); q.param (3, ProEq::dyn).setBase (1); q.param (3, ProEq::thr).setValue (-48); q.param (3, ProEq::range).setValue (-9); q.selected = 3;
    auto lfo = r.addModulator ("lfo"); auto env = r.addModulator ("env"); auto st = r.addModulator ("steps"); r.macros->params[0]->setBase (0.7f);
    r.connect (lfo->id, f->id, "cut", 0.25f); r.connect (Rack::macroSourceId (0), f->id, "res", 0.45f); r.connect (env->id, drive->id, "drive", 0.4f); r.connect (Rack::macroSourceId (0), drive->id, "tone", -0.5f); auto rv = r.lane (1).modules[0]; r.connect (lfo->id, rv->id, "mix", -0.2f); r.connect (Rack::macroSourceId (0), rv->id, "mix", 0.3f); r.connect (lfo->id, rv->id, "decay", 0.12f); r.connect (env->id, rv->id, "decay", 0.2f); r.connect (st->id, rv->id, "decay", 0.15f); r.resetHistory();
    auto hover = [&] (RafEditor& ed) { std::vector<EqGraph*> v; collect<EqGraph> (ed, v); for (auto* g : v) if (g->isVisible() && g->getWidth() > 600) { const auto at = g->node (1); const auto now = Time::getCurrentTime(); g->mouseMove (MouseEvent (Desktop::getInstance().getMainMouseSource(), at, ModifierKeys(), 0, 0, 0, 0, 0, g, g, now, at, now, 1, false)); } };
    shot (*p, "faz3-proeq-buyuk", 1240, 800, m.get()); shot (*p, "faz3-proeq-fare", 1240, 800, m.get(), hover); shot (*p, "faz3-lanes", 1240, 800); r.setBands (kMidSide); shot (*p, "faz3-midside", 1240, 800); shot (*p, "faz3-midside-dar", 1080, 640); r.setBands (0); shot (*p, "faz3-knob-yakin", 1240, 800, nullptr, {}, 3.0f, { 0, 100, 480, 260 });
    p->uiCompact = true; r.setBands (kMidSide); shot (*p, "faz3-compact", 980, 330); p->uiCompact = false; r.setBands (0);
    const File lt = flLightTheme(); if (lt.existsAsFile()) { SharedResourcePointer<ThemeManager> tm; tm->set (ThemeManager::fromFile, lt); shot (*p, "faz3-tema-acik", 1240, 800, m.get()); shot (*p, "faz3-tema-acik-lanes", 1240, 800); tm->set (ThemeManager::rafDark); }
}
