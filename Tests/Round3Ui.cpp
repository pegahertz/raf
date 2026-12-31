// v2.6 UI: ghost band, curve grab, Range handle and node buttons of the large Pro EQ, sidechain spectrum, Live button. The mouse is sent to a real window
#include "ProEqView.h"
#include "UiKit.h"
#include "Round3Kit.h"

namespace
{
int amberIn (const Image& im, juce::Rectangle<int> area) { const auto c = EqGraph::sideColour(); int n = 0; area = area.getIntersection (im.getBounds()); for (int x = area.getX(); x < area.getRight(); ++x) n += inked (im, x, area.getY(), area.getBottom(), c) > 0 ? 1 : 0; return n; }
void save (const Image& im, const File& f) { f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); check (im.isValid(), f.getFileName()); }

// When a child appears JUCE asks for the real mouse, which is somewhere else during a test
bool inside = true; struct FakePointer { FakePointer() { inside = true; EqGraph::pointerInside = [] { return inside; }; } ~FakePointer() { EqGraph::pointerInside = nullptr; } };
void onScreen (Desk& d) { SetWindowPos ((HWND) d.ed->getWindowHandle(), HWND_TOPMOST, GetSystemMetrics (SM_XVIRTUALSCREEN) + 60, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); pump (60); }

void graphMouse()
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto& q = dynamic_cast<ProEq&> (*m); r.changed(); r.resetHistory(); Desk d (*p); onScreen (d); const FakePointer fake;
    // The card stays as it was: no ghost, no buttons
    { auto cards = d.all<EqGraph>(); check (cards.size() == 1, "graph on the card"); if (cards.size() == 1) { auto& c = *cards[0]; d.send (d.at (c, { c.xOf (1000), c.yOf (0) }), 0); check (! c.ghostShown() && ! c.bar.isVisible(), "no ghost on the small graph"); d.drag (d.at (c, { c.xOf (1000), c.yOf (0) }), d.at (c, { c.xOf (1500), c.yOf (5) })); check (! q.bandOn (0), "dragging on the card adds nothing"); } }

    d.raf().toggleEditor (m.get()); pump (100); auto* e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); check (e != nullptr, "large editor"); if (e == nullptr) return; auto& g = e->graph;
    auto at = [&] (float hz, float db) { return d.at (g, { g.xOf (hz), g.yOf (db) }); }; auto off = [&] { inside = false; d.send ({ 300, 20 }, 0); pump (60); inside = true; };

    // --- Ghost
    struct { float hz; int type; const char* note; } const spots[] { { 60, eq::lowShelf, "B1" }, { 142, eq::bell, "C#3" }, { 1000, eq::bell, "B5" }, { 9500, eq::highShelf, "D9" } };
    const auto calm = pictureOf (g);
    for (auto& s : spots)
    {
        d.send (at (s.hz, -5), 0); const auto t = g.ghostText(); check (g.ghostShown() && ! g.ghostGrabs() && g.ghostSpec().type == s.type, "ghost at " + String (s.hz, 0) + " Hz: type " + String (g.ghostSpec().type)); say ("ghost: " + t);
        check (t.contains (s.note) && t.contains ("Hz") && t.contains ("dB"), "readout " + t); const auto im = pictureOf (g); int changed = 0; for (int x = 0; x < im.getWidth(); x += 2) for (int y = 0; y < im.getHeight(); y += 2) changed += im.getPixelAt (x, y) != calm.getPixelAt (x, y) ? 1 : 0; check (changed > 60, "ghost is drawn: " + String (changed));
    }
    check (! q.bandOn (0) && ! r.canUndo(), "hovering changes nothing"); off(); check (! g.ghostShown(), "ghost leaves with the mouse");
    d.twice (at (142, -5)); check (q.bandOn (0) && (int) q.base (0, ProEq::type) == eq::bell && std::abs (q.base (0, ProEq::gain) + 5) < 0.7f, "double-click adds the band the ghost showed"); d.send (at (142, -5), 0); check (! g.ghostShown(), "no ghost over a node"); { d.twice (at (190, -5)); check (q.bandOn (1), "a second band right beside the new one: its buttons are not in the way"); r.undo(); pump (80); } r.undo(); pump (80); check (! q.bandOn (0), "undo");

    // --- Curve grab
    d.send (at (700, 0.3f), 0); check (g.ghostGrabs() && std::abs (g.ghostPoint().y - g.yOf (0)) < 1, "ghost sits on the 0 dB line"); d.click (at (700, 0)); check (! q.bandOn (0) && ! r.canUndo(), "a click on the line adds nothing");
    d.drag (at (700, 0), at (900, 6)); check (q.bandOn (0) && std::abs (q.base (0, ProEq::freq) / 900 - 1) < 0.04f && std::abs (q.base (0, ProEq::gain) - 6) < 0.5f && (int) q.base (0, ProEq::type) == eq::bell, "one drag makes a band: " + String (q.base (0, ProEq::freq)) + " Hz, " + String (q.base (0, ProEq::gain)) + " dB"); check (q.selected == 0, "it is selected");
    r.undo(); pump (80); check (! q.bandOn (0) && ! r.canUndo(), "one undo step"); r.redo(); pump (80); check (q.bandOn (0), "redo");
    { const float hz = 560, y = g.curveDb (g.xOf (hz)); d.send (at (hz * 1.02f, y), 0); d.send (at (hz, y), 0);      /* twice: the buttons vanish on the first move, and JUCE then asks for the real mouse */ check (y > 1 && g.ghostGrabs() && std::abs (g.ghostPoint().y - g.yOf (y)) < 2, "the ghost follows the curve: " + String (y, 1) + " dB"); d.drag (at (hz, y), at (hz, y - 4)); check (q.bandOn (1) && std::abs (q.base (1, ProEq::gain) + 4) < 0.6f, "pulled 4 dB down: " + String (q.base (1, ProEq::gain))); r.undo(); pump (80); }
    d.drag (at (40, 0), at (40, 5)); check ((int) q.base (1, ProEq::type) == eq::lowShelf, "low shelf from the line"); r.undo(); pump (80);
    { d.send (at (3000, 6), 0); check (g.ghostShown() && ! g.ghostGrabs(), "away from the curve"); d.drag (at (3000, 6), at (4000, 8)); check (! q.bandOn (1), "a drag away from the curve adds nothing"); }

    // --- Buttons beside the node
    auto hoverNode = [&] (int b) { d.send (at (q.base (b, ProEq::freq), q.base (b, ProEq::gain)), 0); pump (60); }; auto press = [&] (IconButton& b) { hoverNode (0); check (g.bar.isVisible(), "buttons beside the node"); d.click (d.mid (b)); pump (60); };
    q.selected = 0; hoverNode (0); check (g.bar.isVisible() && g.getLocalBounds().contains (g.bar.getBounds()) && ! g.bar.getBounds().contains (g.node (0).toInt()), "buttons are inside the graph, off the node: " + g.bar.getBounds().toString());
    press (g.bar.on); check (q.bypassed (0) && q.bandOn (0) && std::abs (g.curveDb (g.xOf (900))) < 0.05f, "Bypass: the band stays, the curve is flat"); press (g.bar.on); check (! q.bypassed (0) && g.curveDb (g.xOf (900)) > 5, "and back");
    press (g.bar.solo); check (q.solo == 0, "Solo"); press (g.bar.solo); check (q.solo == -1, "Solo off");
    press (g.bar.dyn); check (q.dynamic (0), "Dynamic on"); check (q.base (0, ProEq::relAuto) > 0.5f && q.heardFull (0) == false && q.base (0, ProEq::scBand) < 0.5f, "new dynamic band: Auto Release, sidechain Full");
    off(); check (! g.bar.isVisible(), "the buttons leave with the mouse");

    // --- Range handle
    q.param (0, ProEq::range).setValue (-9); r.commit(); pump (100); check (g.hasRangeHandle (0), "Range handle"); const auto h = g.rangeHandle (0); check (std::abs (h.y - g.yOf (-3)) < 1.5f, "it stands at gain + range"); const int steps = r.canUndo() ? 1 : 0; check (steps == 1, "history");
    d.drag (d.at (g, h), d.at (g, { h.x, h.y + (g.yOf (-7) - g.yOf (-3)) })); check (std::abs (q.base (0, ProEq::range) + 13) < 0.6f && std::abs (q.base (0, ProEq::gain) - 6) < 0.5f, "drag: Range " + String (q.base (0, ProEq::range), 1) + " dB, Gain untouched"); r.undo(); pump (80); check (std::abs (q.base (0, ProEq::range) + 9) < 0.1f, "one undo step");
    q.param (0, ProEq::range).setValue (0); r.commit(); pump (60); check (std::abs (g.rangeHandle (0).y - g.node (0).y) >= 18, "at Range 0 the handle still has room"); q.param (0, ProEq::range).setValue (-9); r.commit(); pump (60);

    // --- Bottom strip: sidechain listening range and Auto Release
    check (d.knob (&q, "b1_scm") == nullptr && d.knob (&q, "b1_ra") != nullptr, "SC range appears with the sidechain only"); q.param (0, ProEq::ext).setBase (1); r.commit(); pump (100); check (d.knob (&q, "b1_scm") != nullptr, "SC: Full / Band"); auto* rel = d.knob (&q, "b1_rel"); check (rel != nullptr && ! rel->isEnabled(), "Release rests while Auto is on");
    { std::vector<ParamControl*> row; for (auto* c : d.all<ParamControl>()) if (c->node.get() == &q && c->param->def.id.startsWith ("b1_")) row.push_back (c); bool clear = true; for (auto* a : row) for (auto* b : row) if (a != b && a->getScreenBounds().reduced (1).intersects (b->getScreenBounds().reduced (1))) clear = false; check (clear && row.size() >= 12, "controls do not overlap: " + String ((int) row.size())); for (auto* c : row) check (d.ed->getScreenBounds().contains (c->getScreenBounds()), c->param->def.id + " fits"); }
    q.param (0, ProEq::relAuto).setBase (0); r.commit(); pump (100); rel = d.knob (&q, "b1_rel"); check (rel != nullptr && rel->isEnabled(), "Release works again"); q.param (0, ProEq::relAuto).setBase (1); r.commit(); pump (60);
    { auto menu = g.bandMenu (0); for (auto* s : { "Auto Release", "Bypass band", "Trigger from sidechain" }) check (itemOf (menu, s) != nullptr, String ("menu: ") + s); check (itemOf (menu, "Fast detector, release from 1 ms (made before v2.6)") == nullptr, "nothing to update in a new band"); q.param (0, ProEq::since26).setBase (0); auto* i = itemOf (g.bandMenu (0), "Fast detector, release from 1 ms (made before v2.6)"); check (i != nullptr, "an old band offers the new detector"); if (i) i->action(); check (q.base (0, ProEq::since26) > 0.5f, "updated"); }
    press (g.bar.remove); check (! q.bandOn (0), "Delete");

    // --- All bands in use: nothing to add
    for (int b = 0; b < ProEq::maxBands; ++b) band (q, b, eq::bell, 60 * std::pow (1.6f, (float) b), -8, 3); r.commit(); pump (100); d.send (at (400, 8), 0); check (! g.ghostShown(), "no ghost with 12 bands"); check (allocs == 0, "no allocation on the audio thread");
}

void sideSpectrum()
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto& q = dynamic_cast<ProEq&> (*m); band (q, 0, eq::bell, 2000, 0, 1); q.selected = -1; r.changed(); r.resetHistory(); Desk d (*p); d.raf().toggleEditor (m.get()); pump (80); auto* e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); if (e == nullptr) { check (false, "large editor"); return; } auto& g = e->graph; SideTape t (*p); d.send ({ 300, 20 }, 0);
    auto low = [&] { const auto plot = g.plot().toNearestInt(); return juce::Rectangle<int> ((int) g.xOf (35), plot.getY(), (int) (g.xOf (200) - g.xOf (35)), plot.getHeight()); };
    q.analyzer = 1; t.go (60); check (! g.drawsSide(), "no band listens: no sidechain layer"); const int none = amberIn (pictureOf (g), low());
    q.showSide = true; t.go (90); const int shown = amberIn (pictureOf (g), low()); say ("sidechain line: " + String (none) + " columns without, " + String (shown) + " with, level at 52 Hz " + String (g.sideLevel (g.xOf (52)), 2)); check (g.drawsSide() && shown > none + 40, "Sidechain in the Spectrum menu draws the line"); { float lo = 0, hi = 0; for (int i = 0; i < 100; ++i) { t.go (1); lo = jmax (lo, g.sideLevel (g.xOf (60))); hi = jmax (hi, g.sideLevel (g.xOf (1500))); } check (lo > hi + 0.1f, "the kick shows at the bottom: " + String (lo, 2) + " / " + String (hi, 2)); }
    q.showSide = false; t.go (40); check (! g.drawsSide(), "off again"); band (q, 0, eq::bell, 60, 0, 4, true, true); r.commit(); t.go (60); check (g.drawsSide(), "a band that listens to the sidechain brings it");
    // Freeze holds the picture while the sound goes on
    auto* i = itemOf (g.spectrumMenu(), "Freeze"); check (i != nullptr, "Freeze in the menu"); if (i) i->action(); check (g.frozen, "frozen"); q.param (0, ProEq::dyn).setBase (0); r.commit(); t.go (120); const auto a = pictureOf (g); t.go (25); const auto b = pictureOf (g); int moved = 0; for (int x = 0; x < a.getWidth(); x += 3) for (int y = 0; y < a.getHeight(); y += 3) moved += a.getPixelAt (x, y) != b.getPixelAt (x, y) ? 1 : 0; check (moved == 0, "the frozen picture stands still: " + String (moved)); if (auto* j = itemOf (g.spectrumMenu(), "Freeze")) j->action(); t.go (25); const auto c = pictureOf (g); moved = 0; for (int x = 0; x < a.getWidth(); x += 3) for (int y = 0; y < a.getHeight(); y += 3) moved += a.getPixelAt (x, y) != c.getPixelAt (x, y) ? 1 : 0; check (moved > 200, "and moves again: " + String (moved));
    { MemoryBlock mb; q.showSide = true; p->getStateInformation (mb); auto z = make(); z->setStateInformation (mb.getData(), (int) mb.getSize()); auto* n = dynamic_cast<ProEq*> (z->rack.lane (0).modules[0].get()); check (n != nullptr && n->showSide, "the choice is saved"); } check (allocs == 0, "no allocation on the audio thread");
}

TextButton* named (Component& c, const String& text) { std::vector<TextButton*> all; collect (c, all); for (auto* b : all) if (b->isShowing() && b->getButtonText() == text) return b; return nullptr; }
void liveButton()
{
    auto p = make(); auto& r = p->rack; auto pitch = r.addInternal (0, -1, "pitch"); pitch->find ("semi")->setValue (3); auto spect = r.addInternal (1, -1, "spect"); auto q = r.addInternal (2, -1, "proeq"); q->find ("phase")->setValue (2); r.master->find ("prot")->setValue (2); r.changed(); r.resetHistory(); Desk d (*p); auto* b = named (*d.ed, "Live"); check (b != nullptr, "Live button"); if (b == nullptr) return;
    check (b->getTooltip() == "Low latency mode for live playing; bypassed automatically during offline render", "tooltip"); check (! b->getToggleState(), "off by default"); const auto before = pictureOf (*d.ed); d.click (d.mid (*b)); pump (150); check (r.isLive() && b->getToggleState() && ! r.canUndo(), "one click, no undo step"); check (p->getLatencySamples() <= 72, "latency " + String (p->getLatencySamples()));
    auto orange = [&] (Component* c, int h) { if (c == nullptr) return 0; const auto im = pictureOf (*c); int n = 0; for (int x = 0; x < im.getWidth(); ++x) n += inked (im, x, 0, jmin (h, im.getHeight()), col::macro) > 3 ? 1 : 0; return n; }; for (auto* k : { pitch.get(), spect.get(), q.get() }) check (orange (cardOf (d, k), 24) >= 12, k->name + " card shows LIVE");
    auto plain = r.addInternal (0, -1, "filter"); r.changed(); pump (150); check (orange (cardOf (d, plain.get()), 24) < 12, "a Filter card does not"); d.click (d.mid (*b)); pump (150); check (! r.isLive() && p->getLatencySamples() > 1000, "off: latency back"); check (orange (cardOf (d, pitch.get()), 24) < 12, "tag gone");

    // The top bar at its narrowest, both views, Multiband on: nothing on top of anything else
    r.setBands (3); r.setLinearSplit (true); r.setLive (true); r.commit();
    for (auto [compact, w] : { std::pair { false, 1080 }, std::pair { true, 980 }, std::pair { false, 1280 } })
    {
        d.raf().setCompact (compact); d.raf().setSize (w, d.raf().getHeight()); pump (150); std::vector<TextButton*> all; for (auto* x : d.all<TextButton>()) if (d.ed->getLocalArea (x, x->getLocalBounds()).getY() < 36) all.push_back (x); bool clear = true; String who; for (auto* x : all) for (auto* y : all) if (x != y && d.ed->getLocalArea (x, x->getLocalBounds()).intersects (d.ed->getLocalArea (y, y->getLocalBounds()))) { clear = false; who = x->getButtonText() + " / " + y->getButtonText(); }
        check (clear && all.size() >= 10, "top bar at " + String (w) + ": " + who); for (auto* x : all) check (TextLayout().getWidth() >= 0 && x->getWidth() >= 20 && d.ed->getLocalBounds().contains (d.ed->getLocalArea (x, x->getLocalBounds())), x->getButtonText() + " fits"); check (named (*d.ed, "LIVE: Min") != nullptr, "the crossover says it plays Min Phase");
    }
}
}

void round3Ui() { graphMouse(); sideSpectrum(); liveButton(); }

//==============================================================================
void round3Shots (const String& dir)
{
    const File out (dir); out.createDirectory(); auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto& q = dynamic_cast<ProEq&> (*m);
    band (q, 0, eq::lowCut, 28, 0, 0.707f); band (q, 1, eq::bell, 62, 1.5f, 2.2f, true, true); band (q, 2, eq::bell, 330, -3.5f, 1.3f); band (q, 3, eq::bell, 2600, 3, 1.6f); band (q, 4, eq::highShelf, 8200, 3.5f, 0.707f); q.param (1, ProEq::range).setValue (-10); q.selected = 1; q.analyzer = 1; r.presetName = "Kick and bass"; r.changed(); r.resetHistory();
    auto shot = [&] (const String& name, Module* editor, int w, int h, bool compact, bool ghost, float zoom)
    {
        p->uiCompact = compact; (compact ? p->uiCompactW : p->uiWidth) = w; (compact ? p->uiCompactH : p->uiHeight) = h; Desk d (*p); onScreen (d); const FakePointer fake; if (editor) d.raf().toggleEditor (editor); pump (80); auto* e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); SideTape t (*p); for (int i = 0; i < 190; ++i) { t.go (3, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); }
        for (int i = 0; i < 3; ++i) { t.go (1, 0); if (e != nullptr) { auto& g = e->graph; const auto n = g.node (jmax (0, q.selected)); d.send (d.at (g, ghost ? juce::Point<float> (g.xOf (980), g.yOf (-7)) : n.translated (-14, 14)), 0); } dynamic_cast<Timer*> (d.ed.get())->timerCallback(); }
        save (pictureOf (*d.ed, zoom), out.getChildFile (name + ".png"));
    };
    auto look = [&] (const String& s) { shot ("proeq-v2-" + s, m.get(), 1280, 800, false, false, 1.5f); shot ("proeq-v2-ghost-" + s, m.get(), 1280, 800, false, true, 1.5f); shot ("proeq-v2-1080-" + s, m.get(), 1080, 640, false, false, 1.0f); shot ("proeq-v2-compact-" + s, m.get(), 1200, 360, true, false, 1.0f); }; look ("dark");
    SharedResourcePointer<ThemeManager> tm; const auto lt = flLightTheme(); if (lt.existsAsFile()) { tm->set (ThemeManager::fromFile, lt); look ("light"); tm->set (ThemeManager::rafDark); }
    p = make(); auto& k = p->rack; k.addInternal (0, -1, "pitch"); k.addInternal (0, -1, "filter"); k.addInternal (1, -1, "spect"); k.addInternal (2, -1, "proeq")->find ("phase")->setValue (2); k.setBands (3); k.setLinearSplit (true); k.master->find ("prot")->setValue (2); k.setLive (true); k.changed(); k.resetHistory(); shot ("live-1280", nullptr, 1280, 800, false, false, 1.0f); shot ("live-1080", nullptr, 1080, 640, false, false, 1.0f); shot ("live-compact", nullptr, 980, 330, true, false, 1.0f);
}
