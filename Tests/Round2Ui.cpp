// v2.4 UI: the Granulator screen and its large editor. The mouse is sent to a real window
#include "GranulatorView.h"
#include "SpectralView.h"
#include "ProEqView.h"
#include "UiKit.h"
#include "SiteClip.h"

static File tempWav (const String& name, double secs, bool pattern)
{
    const File f = File::getSpecialLocation (File::tempDirectory).getChildFile ("raf-test").getNonexistentChildFile (name, ".wav"); f.getParentDirectory().createDirectory(); const int n = (int) (secs * 48000); AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i) { const double t = i / 48000.0, u = t - std::floor (t / 0.35) * 0.35; const float x = pattern ? (float) (std::exp (-u * 9) * std::sin (MathConstants<double>::twoPi * (180 + 90 * std::floor (t / 0.35)) * t)) * 0.8f : 0.5f * tone (i, 440); b.setSample (0, i, x); b.setSample (1, i, x * 0.8f); }
    WavAudioFormat wf; std::unique_ptr<OutputStream> os = f.createOutputStream(); if (auto w = wf.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (2).withBitsPerSample (24))) w->writeFromAudioSampleBuffer (b, 0, n); return f;
}

static void granulatorUi()
{
    const File a = tempWav ("tane", 3.0, true), b = tempWav ("tane", 2.0, true); auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "grain"); auto& g = dynamic_cast<Granulator&> (*m); r.changed(); r.resetHistory();
    auto value = [&] (const char* id) { auto* q = m->find (id); return q->def.toValue (q->base); };

    // --- With the editor closed: an old sound file does not stay in memory, no grain data is written
    {
        Tape t (*p); check (g.loadFile (a).isEmpty(), "birinci dosya"); m->find ("mode")->setValue (1); m->find ("trig")->setValue (0); r.changed(); t.go (30, beat); check (g.loadFile (b).isEmpty(), "ikinci dosya"); const int held = g.heldSamples(); t.go (60, beat, 12); check (held == 2 && g.heldSamples() == 1, "editor kapaliyken eski ornek silindi: " + String (held) + " -> " + String (g.heldSamples()));
        float sum = 0; for (auto& x : g.grainAmp) sum += x.load(); check (exactlyEqual (sum, 0.0f), "ekran yokken tane verisi yazilmaz"); check (allocs == 0, "ses thread'inde bellek ayrilmadi"); m->find ("mode")->setValue (0); r.commit(); r.resetHistory();
    }

    Desk d (*p); Tape t (*p); auto& raf = d.raf(); auto* v = only<GrainView> (raf); check (v != nullptr, "kart ekrani"); if (v == nullptr) return;
    auto place = [&] (GrainView& w, float at, float y = 0.6f) { const auto q = w.plot(); return d.at (w, { q.getX() + q.getWidth() * at, q.getY() + q.getHeight() * y }); };

    // --- Live: the Position line stays under the mouse, the edge of Spray can be dragged; each is a single undo step
    {
        m->find ("spray")->setValue (0.4f); r.commit(); r.resetHistory(); t.go (30, beat); d.drag (place (*v, 0.9f), place (*v, 0.75f)); check (std::abs (value ("pos") - 1000) < 25, "Live Position 0.75 -> " + String (value ("pos"), 0) + " ms"); check (r.canUndo(), "geri alinabilir"); t.go (20, beat); check (std::abs (v->head() - 0.75f) < 0.01f, "cizgi farenin birakildigi yerde: " + String (v->head(), 3));
        const float edge = v->head() - v->reach(); d.drag (place (*v, edge), place (*v, 0.65f)); check (std::abs (value ("spray") - 0.8f) < 0.05f, "Live Spray kenari: " + String (value ("spray"), 2)); r.undo(); check (std::abs (value ("spray") - 0.4f) < 0.01f && std::abs (value ("pos") - 1000) < 25, "Spray tek adimda geri alindi"); r.undo(); check (! r.canUndo(), "Position tek adimdi");
    }

    // --- Scrolling waveform: columns are not computed again, they only move (the edges do not shimmer)
    {
        m->find ("dens")->setValue (0.5f); m->find ("spray")->setValue (0); m->find ("pos")->setValue (0); r.commit(); auto quiet = [] (int64 i, double, float& l, float& q) { l = q = 0.7f * (float) std::abs (std::sin ((double) i * 0.00021)) * saw (i, 300); }; t.go (420, quiet, 4); v->refresh();
        const auto one = pictureOf (*v); t.go (24, quiet, 0); v->refresh(); const auto two = pictureOf (*v); const auto area = v->plot().toNearestInt(); const int W = area.getWidth(), y0 = area.getY() + 14, y1 = area.getBottom() - 14; int best = -1, least = 1 << 30;
        for (int s = 1; s < 30; ++s) { int off = 0; for (int x = area.getX() + 4; x < area.getX() + W - s - 44; ++x) { bool same = true; for (int y = y0; y < y1; ++y) { const auto c = one.getPixelAt (x + s, y), e = two.getPixelAt (x, y); same &= std::abs (c.getRed() - e.getRed()) + std::abs (c.getGreen() - e.getGreen()) + std::abs (c.getBlue() - e.getBlue()) < 24; } off += same ? 0 : 1; } if (off < least) { least = off; best = s; } }
        const double want = 24 * 512 / 48000.0 / Granulator::liveSecs * W; check (std::abs (best - want) < 2.0 && least <= W / 12, "kayan dalga: " + String (best) + " piksel (beklenen " + String (want, 1) + "), " + String (least) + "/" + String (W) + " sutun degisti"); say ("Granulator dalgasi " + String (best) + " piksel kaydi, " + String (least) + "/" + String (W) + " sutun degisti (zaman cizgileri dahil)");
    }

    // --- Scan: the region moves along with the read position
    {
        m->find ("dens")->setValue (30); m->find ("spray")->setValue (0.2f); m->find ("scan")->setValue (1); m->find ("frz")->setValue (1); r.commit(); t.go (10, beat); const float h0 = v->head(); t.go (47, beat, 0); v->refresh(); t.go (2, beat, 0); float moved = v->head() - h0; moved -= std::floor (moved); const float want = 47 * 512 / 48000.0f / Granulator::liveSecs; check (std::abs (moved - want) < 0.02f, "tarama okuma yerini yurutuyor: " + String (moved, 3) + " (beklenen " + String (want, 3) + ")");
        t.go (20, beat); int shown = 0; for (int i = 0; i < Granulator::G; ++i) shown += g.grainAmp[i].load() > 0 ? 1 : 0; check (shown > 0, "taneler ekrana yaziliyor: " + String (shown)); m->find ("scan")->setValue (0); m->find ("frz")->setValue (0); r.commit();
    }

    // --- Large editor: the icon opens it, a file is dropped, settings change with the mode, the card is not fed
    {
        auto* c = cardOf (d, m.get()); auto* b = iconIn (*c, IconButton::expand); check (b != nullptr, "kartta buyutme ikonu"); if (b == nullptr) return; d.click (d.mid (*b)); pump (80); auto* e = dynamic_cast<GranulatorEditor*> (raf.getEditor()); check (e != nullptr, "buyuk duzenleyici acildi"); if (e == nullptr) return;
        auto shown = [&] (const char* id) { auto* k = d.knob (m.get(), id); std::vector<ParamControl*> in; collect<ParamControl> (*e, in); return k != nullptr && std::find (in.begin(), in.end(), k) != in.end(); }; check (shown ("pos") && shown ("frz") && ! shown ("fpos") && ! shown ("trig"), "Live ayarlari");
        ComponentPeer::DragInfo di; di.files.add (a.getFullPathName()); di.position = place (e->wave, 0.5f).toInt(); const bool took = d.peer->handleDragMove (di); d.peer->handleDragDrop (di); pump (150); check (took && g.getSample() != nullptr && e->wave.sampleMode(), "dosya buyuk ekrana birakildi"); pump (80); check (shown ("fpos") && shown ("trig") && ! shown ("pos"), "Sample ayarlari");
        m->find ("trig")->setValue (0); m->find ("spray")->setValue (0.5f); m->find ("pan")->setValue (100); r.commit(); r.resetHistory(); t.go (30, beat); d.drag (place (e->wave, 0.8f), place (e->wave, 0.4f)); check (std::abs (value ("fpos") - 0.4f) < 0.01f, "Sample Position: " + String (value ("fpos"), 3)); t.go (20, beat); check (std::abs (e->wave.reach() - 0.25f / 3) < 0.01f, "Spray saniyeyle olculur: " + String (e->wave.reach(), 3));
        const float right = e->wave.head() + e->wave.reach(); d.drag (place (e->wave, right), place (e->wave, 0.5f)); check (std::abs (value ("spray") - 0.6f) < 0.03f, "sag kenar Spray'i ayarladi: " + String (value ("spray"), 2)); ModifierKeys::currentModifiers = ModifierKeys (ModifierKeys::shiftModifier); d.drag (place (e->wave, 0.2f), place (e->wave, 0.2f + 32.0f / e->wave.plot().getWidth()), ModifierKeys::shiftModifier); ModifierKeys::currentModifiers = ModifierKeys(); check (std::abs (value ("fpos") - 0.4f) < 0.01f && std::abs (value ("spray") - 0.8f) < 0.03f, "Shift + surukleme yalnizca Spray: " + String (value ("spray"), 2)); r.undo(); r.undo(); check (std::abs (value ("spray") - 0.5f) < 0.01f && std::abs (value ("fpos") - 0.4f) < 0.01f, "iki Spray adimi geri alindi"); r.undo(); check (! r.canUndo() || std::abs (value ("fpos") - 0.8f) < 0.5f, "geri alma adimlari");
        // Grains: their place is inside the Spray region; pan spreads to both sides
        m->find ("fpos")->setValue (0.4f); m->find ("spray")->setValue (0.3f); m->find ("size")->setValue (60); m->find ("dens")->setValue (60); r.commit(); t.go (20, beat); float lo = 1, hi = 0, left = 0, rightPan = 0; for (int k = 0; k < 60; ++k) { t.go (2, beat); for (int i = 0; i < Granulator::G; ++i) if (g.grainAmp[i].load() > 0) { const float x = g.grainPos[i].load(), q = g.grainPan[i].load(); lo = jmin (lo, x); hi = jmax (hi, x); left = jmin (left, q); rightPan = jmax (rightPan, q); } }
        const float w = e->wave.reach(), size = 0.06f / 3; check (lo > 0.4f - w - 0.01f && hi < 0.4f + w + size + 0.01f && hi - lo > w, "taneler Spray bolgesinde: " + String (lo, 3) + " - " + String (hi, 3)); check (left < -0.5f && rightPan > 0.5f, "taneler iki yana dagiliyor: " + String (left, 2) + " / " + String (rightPan, 2)); say ("Granulator taneleri: yer " + String (lo, 3) + "-" + String (hi, 3) + " (bolge " + String (0.4f - w, 3) + "-" + String (0.4f + w, 3) + "), pan " + String (left, 2) + "/" + String (rightPan, 2));
        check (e->rows.rowCount() >= 1 && e->rows.getBottom() <= e->getHeight() && e->wave.getHeight() > 80, "yerlesim: " + String (e->rows.rowCount()) + " satir, dalga " + String (e->wave.getHeight()) + " px"); raf.closeEditor(); pump (60); check (raf.getEditor() == nullptr, "kapandi");
    }
    // --- Grain data stops when the card is folded
    { m->collapsed = true; r.commit(); pump (100); t.go (60, beat, 0); const float s0 = g.grainPos[0].load(), s1 = g.scanUi.load(); m->find ("scan")->setValue (1); m->find ("frz")->setValue (1); t.go (60, beat, 0); check (exactlyEqual (s0, g.grainPos[0].load()) && exactlyEqual (s1, g.scanUi.load()), "kart katlaninca tane verisi yazilmaz"); m->collapsed = false; r.commit(); pump (100); }
    check (allocs == 0, "ses thread'inde bellek ayrilmadi"); g.removeSample(); a.deleteFile(); b.deleteFile();
}

static void spectralUi()
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "spect"); auto& s = dynamic_cast<Spectral&> (*m); r.changed(); r.resetHistory(); auto value = [&] (const char* id) { auto* q = m->find (id); return q->def.toValue (q->base); };
    auto sine = [] (double hz, float g) { return [hz, g] (int64 i, double, float& l, float& q) { l = q = g * tone (i, hz); }; };
    { Tape t (*p); t.go (60, sine (440, 0.5f), 0); check (s.seq.load() == 0, "ekran yokken spektrum yazilmaz"); }
    Desk d (*p); Tape t (*p); auto& raf = d.raf(); auto* v = only<SpectralView> (raf); check (v != nullptr, "kart ekrani"); if (v == nullptr) return;
    auto loudest = [] (SpectralView& w, bool out) { int best = 0; float m = 0; for (int n = SpectralView::low; n < SpectralView::low + SpectralView::bars; ++n) if (w.level (n, out) > m) { m = w.level (n, out); best = n; } return best; };

    // --- Spectrum: the note is in the right column, the level at the right height
    for (auto [hz, note] : { std::pair { 110.0, 45 }, { 440.0, 69 }, { 1760.0, 93 }, { 7040.0, 117 } }) { t.go (60, sine (hz, 0.5f)); const int in = loudest (*v, false), out = loudest (*v, true); const float dB = v->level (out, true) * 90 - 90; check (in == note && out == note, String (hz, 0) + " Hz dogru sutunda: " + String (in) + " / " + String (out)); check (std::abs (dB + 6) < 2, "yukseklik " + String (dB, 1) + " dB (beklenen -6)"); }

    // --- Gate line: follows the mouse, a single undo step, a double-click turns it off
    {
        auto at = [&] (SpectralView& w, float db, float x = 0.3f) { const auto q = w.plot(); return d.at (w, { q.getX() + q.getWidth() * x, q.getBottom() - q.getHeight() * (db + 90) / 90 }); }; d.drag (at (*v, -89), at (*v, -30)); check (std::abs (value ("gate") + 31) < 2.5f, "Gate suruklendi: " + String (value ("gate"), 1)); check (r.canUndo(), "geri alinir"); r.undo(); check (value ("gate") < -89.5f && ! r.canUndo(), "tek adimda geri alindi"); r.redo(); pump (60); t.go (4, sine (440, 0.5f)); d.twice (at (*v, value ("gate"))); check (value ("gate") < -89.5f, "cift tik Gate'i kapatti"); r.undo(); r.undo(); r.resetHistory();
        m->find ("gate")->setValue (-40); r.commit(); t.go (90, [] (int64 i, double, float& l, float& q) { l = q = 0.4f * tone (i, 440) + 0.002f * tone (i, 3520); }); check (v->level (105, false) > 0.3f && v->level (105, true) < 0.12f && v->level (69, true) > 0.8f, "Gate altindaki ses cikista yok: " + String (v->level (105, false), 2) + " -> " + String (v->level (105, true), 2)); m->find ("gate")->setValue (-90); r.commit(); r.resetHistory();
    }

    // --- Menu and large editor: scale, Root, keys, conditional settings
    {
        auto run = [&] (const char* text) { auto* i = itemOf (v->menu(), text); check (i != nullptr && i->action != nullptr, String ("menude ") + text); if (i && i->action) i->action(); pump (60); }; run ("Maj Chord"); check (roundToInt (value ("scale")) == 7, "menuden gam"); check (d.knob (m.get(), "root") != nullptr && d.knob (m.get(), "lock") != nullptr, "Root ve Lock kartta belirdi");
        auto* c = cardOf (d, m.get()); auto* b = iconIn (*c, IconButton::expand); check (b != nullptr, "buyutme ikonu"); if (b == nullptr) return; d.click (d.mid (*b)); pump (80); auto* e = dynamic_cast<SpectralEditor*> (raf.getEditor()); check (e != nullptr, "buyuk duzenleyici"); if (e == nullptr) return; auto& w = e->view;
        const auto kb = w.keys(); d.click (d.at (w, { w.xOf (69), kb.getCentreY() })); check (roundToInt (value ("root")) == 9, "tusa tik Root'u sectirdi: " + String (value ("root"), 0)); r.undo(); pump (60); check (roundToInt (value ("root")) == 0, "geri alinir"); r.redo(); pump (60);
        // A Major chord: 466 Hz (A#4) is pulled to the nearest allowed note (A4); the screen shows A4 at the output
        t.go (90, sine (466.16, 0.5f)); check (loudest (w, false) == 70 && loudest (w, true) == 69, "ekran kilidi gosteriyor: giris " + String (loudest (w, false)) + ", cikis " + String (loudest (w, true))); int stray = 0; for (int n = 16; n < 100; ++n) if (! ScaleLock::allows (7, 9, n) && w.level (n, true) > 0.25f) ++stray; check (stray == 0, "gam disi sutunlar bos: " + String (stray));
        m->find ("frz")->setValue (1); r.commit(); t.go (100, [] (int64, double, float& l, float& q) { l = q = 0; }); check (loudest (w, true) == 69 && w.level (69, true) > 0.5f, "Freeze sessizlikte de gorunur"); m->find ("frz")->setValue (0); r.commit(); t.go (150, [] (int64, double, float& l, float& q) { l = q = 0; }); check (w.level (69, true) < 0.05f, "ses bitince ekran bosalir: " + String (w.level (69, true), 2));      // falls at 90 dB/s
        d.click (d.mid (*d.knob (m.get(), "mix"))); m->find ("scale")->setValue (0); r.commit(); pump (100); check (d.knob (m.get(), "root") == nullptr, "Off: Root gizlenir"); raf.closeEditor(); pump (60);
    }
    { m->collapsed = true; r.commit(); pump (100); t.go (40, beat, 0); const auto a = s.seq.load(); t.go (60, beat, 0); check (s.seq.load() == a, "kart katlaninca spektrum yazilmaz"); } check (allocs == 0, "ses thread'inde bellek ayrilmadi");
}

static void bandOf (Module& m, int b, int type, float hz, float gain, float q, int chan = 0, bool dyn = false) { const String s = "b" + String (b) + "_"; auto set = [&] (const char* id, float v) { m.find (s + id)->setValue (v); }; set ("type", (float) type); set ("freq", hz); set ("gain", gain); set ("q", q); set ("chan", (float) chan); if (dyn) { set ("dyn", 1); set ("thr", -30); set ("range", -9); } set ("on", 1); }
static void proEqUi()
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto& q = dynamic_cast<ProEq&> (*m); r.changed(); r.resetHistory(); Desk d (*p); auto& raf = d.raf(); raf.toggleEditor (m.get()); pump (80); auto* e = dynamic_cast<ProEqEditor*> (raf.getEditor()); check (e != nullptr, "duzenleyici"); if (e == nullptr) return; auto& g = e->graph;
    auto on = [&] (float hz, float db) { return d.at (g, { g.xOf (hz), g.yOf (db) }); }; auto type = [&] (int b) { return (int) q.base (b, ProEq::type); };

    // --- Double-click: the type follows the frequency clicked
    { struct { float hz; int type; } const cases[] { { 45, eq::lowShelf }, { 92, eq::lowShelf }, { 112, eq::bell }, { 1000, eq::bell }, { 7200, eq::bell }, { 9000, eq::highShelf }, { 14000, eq::highShelf } }; int b = 0; for (auto& c : cases) { d.twice (on (c.hz, 5)); check (q.bandOn (b) && type (b) == c.type && std::abs (q.base (b, ProEq::freq) / c.hz - 1) < 0.03f && std::abs (q.base (b, ProEq::gain) - 5) < 0.7f, "cift tik " + String (c.hz, 0) + " Hz -> tip " + String (type (b))); ++b; } r.undo(); check (! q.bandOn (6) && q.bandOn (5), "her bant tek geri alma adimi"); for (int k = 0; k < 7; ++k) if (q.bandOn (k)) g.removeBand (k); r.resetHistory(); }

    // --- Solo: the highlighted range is the one the filter lets through
    {
        bandOf (*m, 1, eq::bell, 1000, 6, 1); bandOf (*m, 2, eq::lowShelf, 200, 4, 0.707f); bandOf (*m, 3, eq::highCut, 6000, 0, 0.707f); bandOf (*m, 4, eq::lowCut, 60, 0, 0.707f); bandOf (*m, 5, eq::notch, 3000, 0, 4); r.commit(); pump (120); check (g.soloZone().isEmpty(), "solo yokken vurgu yok"); const auto plain = pictureOf (g);
        struct { int b; float lo, hi; } const zones[] { { 0, 618, 1618 }, { 1, 20, 200 }, { 2, 6000, 20000 }, { 3, 20, 60 }, { 4, 2648, 3399 } };
        for (auto& z : zones)
        {
            q.solo = z.b; pump (120); const auto s = g.soloZone(); check (std::abs (s.getStart() / z.lo - 1) < 0.02f && std::abs (s.getEnd() / z.hi - 1) < 0.02f, "bant " + String (z.b + 1) + " araligi " + String (s.getStart(), 0) + " - " + String (s.getEnd(), 0));
            // In the picture: the range turns yellow and the outside goes dark. Measured in the lowest strip, where there are no curves
            const auto im = pictureOf (g); auto tint = [&] (const Image& i, float hz) { const auto c = i.getPixelAt (roundToInt (g.xOf (hz)), roundToInt (g.plot().getY() + g.plot().getHeight() * 0.9f)); return std::pair { (int) c.getRed() + c.getGreen() - 2 * c.getBlue(), (int) c.getRed() + c.getGreen() + c.getBlue() }; }; const float mid = std::sqrt (s.getStart() * s.getEnd()), out = s.getStart() > 40 ? s.getStart() * 0.8f : s.getEnd() * 1.3f; const auto a = tint (im, mid), a0 = tint (plain, mid), o = tint (im, out), o0 = tint (plain, out); check (a.first > a0.first + 25, "aralik parlak: " + String (a0.first) + " -> " + String (a.first)); check (o.second <= o0.second && o.first - o0.first < a.first - a0.first - 25, "disarisi karanlik: " + String (o0.second) + " -> " + String (o.second));
        }
        q.solo = -1; pump (120); check (g.soloZone().isEmpty(), "solo kapaninca vurgu kalkar");
    }

    // --- The MID / SIDE text does not collide with the threshold meter
    { bandOf (*m, 1, eq::bell, 1000, 6, 1, ProEq::mid, true); q.selected = 0; r.commit(); pump (120); const auto a = g.cornerLabel(), t = g.thresholdLabel(), b = g.thresholdBar(); check (a.getX() >= t.getRight() + 4 && a.getX() >= b.getRight() + 4, "MID yazisi THR'nin saginda: " + String (a.getX(), 0) + " > " + String (t.getRight(), 0)); q.selected = 1; pump (120); check (g.cornerLabel().getX() < g.plot().getX() + 6, "gosterge yokken yazi kosede"); }
}

static TextButton* buttonOf (Component& c, const String& tip) { std::vector<TextButton*> all; collect (c, all); for (auto* b : all) if (b->isVisible() && b->getTooltip().startsWith (tip)) return b; return nullptr; }
static void matchUi()
{
    auto p = make(); auto& r = p->rack; r.addInternal (0, -1, "gain")->find ("gain")->setValue (9); r.changed(); r.commit(); r.resetHistory();
    // The button shows at every width, covers nothing and its text fits
    struct { bool compact; int w, h; } const sizes[] { { false, 1080, 640 }, { false, 1280, 860 }, { false, 2000, 1100 }, { true, 980, 330 }, { true, 1200, 360 } };
    for (auto& s : sizes)
    {
        p->uiCompact = s.compact; (s.compact ? p->uiCompactW : p->uiWidth) = s.w; (s.compact ? p->uiCompactH : p->uiHeight) = s.h; Desk d (*p); auto* b = buttonOf (d.raf(), "Match"); const String where = String (s.compact ? "Compact " : "Full ") + String (s.w); check (b != nullptr, where + ": Match var"); if (b == nullptr) continue; const auto a = b->getBounds(); check (d.raf().getLocalBounds().contains (a) && a.getWidth() >= 60, where + ": pencerenin icinde " + a.toString());
        for (auto* c : d.raf().getChildren()) if (c != b && c->isVisible() && c->getBounds().intersects (a)) check (false, where + ": Match baska bir seyin ustunde " + c->getBounds().toString()); const Font f (d.raf().getLookAndFeel().getTextButtonFont (*b, b->getHeight())); for (auto* t : { "Listening", "No signal", "+12.0 max", "-24.5 dB" }) check (GlyphArrangement::getStringWidth (f, t) < (float) a.getWidth() - 4, where + ": sigar: " + t);
    }
    p->uiCompact = false; p->uiWidth = 1240; p->uiHeight = 800; Desk d (*p); Tape t (*p); auto& raf = d.raf(); auto* b = buttonOf (raf, "Match"); if (b == nullptr) return; auto out = [&] { auto& o = *r.master->params[1]; return o.def.toValue (o.base); }; t.go (40, beat);
    d.click (d.mid (*b)); check (r.isMatching() && b->getToggleState() && b->getButtonText() == "Listening", "tik: dinliyor, dugme yandi: " + b->getButtonText()); for (int k = 0; k < 40 && r.isMatching(); ++k) t.go (10, beat, 3); pump (150); check (std::abs (out() + 9) < 0.3f, "Output esitlendi " + String (out(), 2)); check (b->getButtonText().endsWith (" dB") && ! b->getToggleState(), "sonuc dugmede: " + b->getButtonText()); pump (2600); check (b->getButtonText() == "Match", "sonra adina doner");
    check (raf.keyPressed (KeyPress ('z', ModifierKeys::commandModifier, 0)) && std::abs (out()) < 0.001f && ! r.canUndo(), "tek Ctrl+Z Output'u geri getirir"); d.click (d.mid (*b)); d.click (d.mid (*b)); check (! r.isMatching() && b->getButtonText() == "Match", "ikinci tik vazgecer"); check (allocs == 0, "ses thread'inde bellek ayrilmadi");
}

// Readability and fit: Delta badge, graph scale, Compact cards
static File lightTheme() { return flLightTheme(); }
static float inkContrast (const Image& im, juce::Rectangle<int> a) { float lo = 1.0e9f, hi = 0; Colour dark, bright; for (int y = a.getY(); y < a.getBottom(); ++y) for (int x = a.getX(); x < a.getRight(); ++x) { const auto c = im.getPixelAt (x, y); const float b = col::contrast (c, Colours::black); if (b < lo) { lo = b; dark = c; } if (b > hi) { hi = b; bright = c; } } return col::contrast (dark, bright); }
static void polishUi()
{
    SharedResourcePointer<ThemeManager> tm;
    for (int theme = 0; theme < 2; ++theme)
    {
        if (theme == 1) { if (! lightTheme().existsAsFile()) break; tm->set (ThemeManager::fromFile, lightTheme()); } const String where = theme ? "acik tema: " : "koyu tema: ";
        {
            auto p = make(); auto& r = p->rack; auto comp = r.addInternal (0, -1, "comp"); comp->find ("thr")->setValue (-26); r.changed(); r.resetHistory(); p->uiWidth = 1240; p->uiHeight = 800; Desk d (*p); Tape t (*p); auto* c = cardOf (d, comp.get()); auto* g = c ? only<RollGraph> (*c) : nullptr; check (g != nullptr, "grafik"); if (g == nullptr) continue;
            comp->delta = true; TextButton* note = nullptr; float worst = 99; for (int k = 0; k < 24; ++k) { t.go (3, beat); for (auto* b : d.all<TextButton>()) if (b->getButtonText().startsWith ("Delta") && b->getParentComponent() == &d.raf()) note = b; if (note != nullptr) worst = jmin (worst, inkContrast (pictureOf (*note, 2), note->getLocalBounds().reduced (8, 4) * 2)); } check (note != nullptr && worst > 4.5f, where + "Delta rozeti nabzin her aninda okunur, kontrast " + String (worst, 1)); if (note != nullptr) check (exactlyEqual (note->getAlpha(), 1.0f), "rozet saydamlasmiyor");
            t.go (180, beat); const auto im = pictureOf (*g, 3); const float H = (float) g->getHeight() - 3; const juce::Rectangle<int> zero (9, 9, 30, 24), low (12, roundToInt ((1.5f + H * 27 / 63 - 4.5f) * 3), 60, 27); const float a = inkContrast (im, zero), b = inkContrast (im, low); check (a > 4 && b > 4, where + "grafik olcegi okunur: 0 dB " + String (a, 1) + ", -24 dB " + String (b, 1)); say (where + "Delta rozeti kontrasti " + String (worst, 1) + ", grafik olcegi " + String (a, 1) + " / " + String (b, 1));
        }
        {   // Delta frame: the card title must not change at all while audio runs (some frames used to show black 8x8 squares)
            auto p = make(); auto& r = p->rack; r.addInternal (0, -1, "dist"); auto comp = r.addInternal (0, -1, "comp"); comp->delta = true; r.changed(); p->uiWidth = 1280; p->uiHeight = 860; Desk d (*p); Tape t (*p); t.go (40, beat, 3); auto* c = cardOf (d, comp.get()); if (c == nullptr) continue; const auto strip = d.ed->getLocalArea (c, juce::Rectangle<int> (0, 0, c->getWidth(), 26)); std::vector<Image> all;
            for (int i = 0; i < 40; ++i) { t.go (1, beat, 2); all.push_back (SoftwareImageType().convert (d.ed->createComponentSnapshot (d.ed->getLocalBounds(), true, 1.0f)).getClippedImage (strip).createCopy()); } int bad = 0; for (size_t i = 1; i < all.size(); ++i) { bool same = true; for (int y = 0; y < strip.getHeight() && same; ++y) for (int x = 0; x < strip.getWidth() && same; ++x) same = all[i].getPixelAt (x, y) == all[0].getPixelAt (x, y); bad += same ? 0 : 1; } check (bad == 0, where + "Delta acik kartin basligi her karede ayni, bozuk " + String (bad) + "/39");
        }
        tm->set (ThemeManager::rafDark);
    }
    // Compact: no effect's knob or screen spills out of its card or overlaps; a half-visible card has a fade over it
    int cards = 0, wrong = 0; auto& reg = getModuleRegistry();
    for (int w : { 980, 1200, 1700 }) for (size_t at = 0; at < reg.size(); at += 6)
    {
        auto p = make(); auto& r = p->rack; for (size_t k = at; k < jmin (reg.size(), at + 6); ++k) r.addInternal (0, -1, reg[k].type); r.changed(); p->uiCompact = true; p->uiCompactW = w; p->uiCompactH = w < 1000 ? 330 : 380; Desk d (*p); pump (40);
        for (auto* c : d.all<ModuleCard>())
        {
            ++cards; std::vector<Component*> v; for (auto* x : c->getChildren()) if (x->isVisible() && x->getHeight() > 0) v.push_back (x); String bad; for (size_t i = 0; i < v.size(); ++i) { if (! c->getLocalBounds().contains (v[i]->getBounds())) bad << " tasan " << v[i]->getBounds().toString(); for (size_t k = 0; k < i; ++k) if (v[i]->getBounds().intersects (v[k]->getBounds())) bad << " binen " << v[i]->getBounds().toString() << " / " << v[k]->getBounds().toString(); } if (bad.isNotEmpty()) { ++wrong; std::cout << "  " << w << " " << c->module->type << " kart " << c->getBounds().toString() << bad << std::endl; }
        }
    }
    check (cards > 90 && wrong == 0, "Compact kartlarda tasma yok: " + String (cards) + " kart, " + String (wrong) + " hatali");
    {
        auto p = make(); auto& r = p->rack; r.addInternal (0, -1, "dist"); r.addInternal (0, -1, "comp"); r.changed(); p->uiCompact = true; p->uiCompactW = 980; p->uiCompactH = 330; Desk d (*p); pump (40); LaneView* lane = nullptr; for (auto* l : d.all<LaneView>()) if (l->isShowing()) lane = l; Viewport* view = nullptr; if (lane) { std::vector<Viewport*> v; collect<Viewport> (*lane, v); if (! v.empty()) view = v[0]; } check (view != nullptr && view->getViewedComponent()->getWidth() > view->getWidth() + 30, "satir ekrana sigmiyor (senaryo)"); if (view == nullptr) return;
        auto arrow = [&] (bool right) { const auto im = pictureOf (*lane); const auto a = view->getBounds().withHeight (view->getViewedComponent()->getHeight()); const int x = right ? a.getRight() - 12 : a.getX() + 5, y = a.getCentreY(); return inkContrast (im, { x, y - 7, 7, 14 }) > 3 && col::contrast (im.getPixelAt (right ? a.getRight() - 1 : a.getX(), y - 40), col::panel) < 1.35f; };
        check (arrow (true) && ! arrow (false), "basta yalnizca sagda ok"); view->setViewPosition (40, 0); pump (40); check (arrow (true) && arrow (false), "ortada iki yanda ok"); view->setViewPosition (4000, 0); pump (40); check (! arrow (true) && arrow (false), "sonda yalnizca solda ok");
    }
}

void round2Ui() { granulatorUi(); spectralUi(); proEqUi(); matchUi(); polishUi(); }

//==============================================================================
// CPU share of the new live screens (same method as liveCost: scenes in turn, median of the differences within a round)
void liveCost2()
{
    const File wav = tempWav ("yuk", 6.0, true); auto p = make(); auto& r = p->rack; auto grain = r.addInternal (0, -1, "grain"); auto& g = dynamic_cast<Granulator&> (*grain); grain->find ("dens")->setValue (30); grain->find ("spray")->setValue (0.4f); auto spect = r.addInternal (1, -1, "spect"); spect->find ("scale")->setValue (2); spect->find ("root")->setValue (9); spect->find ("gate")->setValue (-70); r.addInternal (2, -1, "reverb"); r.addModulator ("lfo"); r.changed();
    Desk d (*p); SetWindowPos ((HWND) d.ed->getWindowHandle(), HWND_TOPMOST, GetSystemMetrics (SM_XVIRTUALSCREEN) + 60, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); Tape t (*p); auto& raf = d.raf();
    struct Scene { const char* name; int base; Module* card; Module* editor; bool sample, blind = false; std::vector<double> each {}; }; /* blind: the editor is open, its live screen hidden */ std::vector<Scene> cs { { "Live, ekran yok", -1, nullptr, nullptr, false }, { "Granulator karti, Live", 0, grain.get(), nullptr, false }, { "Live, duzenleyici ekransiz", -1, nullptr, grain.get(), false, true }, { "Granulator duzenleyicisi, Live", 0, nullptr, grain.get(), false }, { "Sample, ekran yok", -1, nullptr, nullptr, true }, { "Granulator karti, Sample", 4, grain.get(), nullptr, true }, { "Sample, duzenleyici ekransiz", -1, nullptr, grain.get(), true, true }, { "Granulator duzenleyicisi, Sample", 4, nullptr, grain.get(), true }, { "Spectral karti", 0, spect.get(), nullptr, false }, { "Spectral, duzenleyici ekransiz", -1, nullptr, spect.get(), false, true }, { "Spectral duzenleyicisi", 0, nullptr, spect.get(), false } };
    std::vector<float> wl (48000 * 4), wr (wl.size()); for (size_t i = 0; i < wl.size(); ++i) beat ((int64) i, (double) i / 48000 * hostBpm / 60, wl[i], wr[i]); auto sound = [&] (int64 i, double, float& l, float& q) { l = wl[(size_t) (i % (int64) wl.size())]; q = wr[(size_t) (i % (int64) wr.size())]; };
    check (g.loadFile (wav).isEmpty(), "dosya"); grain->find ("trig")->setValue (0); grain->find ("scan")->setValue (0.3f);
    for (int n = 0; n < 5; ++n) for (auto& s : cs)
    {
        grain->find ("mode")->setValue (s.sample ? 1.0f : 0.0f); grain->collapsed = s.card != grain.get(); spect->collapsed = s.card != spect.get(); r.commit(); raf.closeEditor(); if (s.editor) raf.toggleEditor (s.editor); if (s.blind) { if (auto* e = dynamic_cast<GranulatorEditor*> (raf.getEditor())) e->wave.setVisible (false); if (auto* e = dynamic_cast<SpectralEditor*> (raf.getEditor())) e->view.setVisible (false); } pump (150); for (int k = 0; k < 20; ++k) t.go (1, sound, 5);
        const double t0 = Time::getMillisecondCounterHiRes(), c0 = cpuSeconds(); int o = 0; while (Time::getMillisecondCounterHiRes() - t0 < 1250) { while (o * 512 / 48.0 < Time::getMillisecondCounterHiRes() - t0) { t.go (1, sound, 0); ++o; } pump (4); } s.each.push_back ((cpuSeconds() - c0) / ((Time::getMillisecondCounterHiRes() - t0) * 0.001) * 100);
    }
    auto median = [] (std::vector<double> v) { std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
    for (auto& s : cs) { double more = 0; if (s.base >= 0) { auto v = s.each; for (size_t i = 0; i < v.size(); ++i) v[i] -= cs[(size_t) s.base].each[i]; more = median (v); } String strict; if (s.editor && ! s.blind) { auto v = s.each; const auto& b = *(&s - 1); for (size_t i = 0; i < v.size(); ++i) v[i] -= b.each[i]; strict = "   (ekrani gizli ayni duzenleyiciye gore %" + String (median (v), 2) + ")"; } say (String (s.name).paddedRight (' ', 34) + "CPU %" + String (median (s.each), 2) + (s.base < 0 ? String() : "   payi %" + String (more, 2)) + strict); if (s.base >= 0) check (more < 1.5, String ("canli ekran yuku: ") + s.name + " %" + String (more, 2)); }
    check (allocs == 0, "ses thread'inde bellek ayrilmadi"); g.removeSample(); wav.deleteFile();
}

//==============================================================================
static void eqShots (const File& out)
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto& q = dynamic_cast<ProEq&> (*m); bandOf (*m, 1, eq::bell, 420, 6, 1.2f, ProEq::mid, true); bandOf (*m, 2, eq::highShelf, 5200, 4, 0.707f, ProEq::side); bandOf (*m, 3, eq::lowCut, 45, 0, 0.707f); bandOf (*m, 4, eq::bell, 2100, -5, 2); q.selected = 0; r.changed(); r.resetHistory();
    auto shot = [&] (const String& name, int solo) { q.solo = solo; p->uiWidth = 1280; p->uiHeight = 860; Desk d (*p); d.raf().toggleEditor (m.get()); pump (60); { Tape t (*p); for (int i = 0; i < 120; ++i) { t.go (3, beat, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); } } d.raf().repaint(); const auto im = d.ed->createComponentSnapshot (d.ed->getLocalBounds(), true, 1.0f); const File f = out.getChildFile (name + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); check (im.isValid(), name); };
    auto bar = [&] (const String& name, bool compact, int w) { q.solo = -1; p->uiCompact = compact; (compact ? p->uiCompactW : p->uiWidth) = w; (compact ? p->uiCompactH : p->uiHeight) = compact ? 330 : 640; Desk d (*p); { Tape t (*p); for (int i = 0; i < 20; ++i) { t.go (3, beat, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); } } const auto im = d.ed->createComponentSnapshot (d.ed->getLocalBounds().withHeight (120), true, 1.5f); const File f = out.getChildFile (name + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); check (im.isValid(), name); p->uiCompact = false; };
    auto both = [&] (const String& s) { shot ("tur2-proeq-solo" + s, 0); shot ("tur2-proeq-solo-shelf" + s, 1); bar ("tur2-match-1080" + s, false, 1080); bar ("tur2-match-compact-980" + s, true, 980); }; both ({}); const File lt = flLightTheme(); if (lt.existsAsFile()) { SharedResourcePointer<ThemeManager> tm; tm->set (ThemeManager::fromFile, lt); both ("-acik"); tm->set (ThemeManager::rafDark); }
}
void round2Shots (const String& dir)
{
    const File out (dir); out.createDirectory(); const File wav = tempWav ("vokal", 5.0, true); auto p = make(); auto& r = p->rack; auto live = r.addInternal (0, -1, "grain"), file = r.addInternal (1, -1, "grain");
    live->find ("spray")->setValue (0.5f); live->find ("pos")->setValue (900); live->find ("dens")->setValue (35); live->find ("pan")->setValue (100); live->find ("prnd")->setValue (0.6f); { auto& g = dynamic_cast<Granulator&> (*file); g.loadFile (wav); } file->find ("mode")->setValue (1); file->find ("trig")->setValue (0); file->find ("fpos")->setValue (0.42f); file->find ("spray")->setValue (0.8f); file->find ("dens")->setValue (45); file->find ("pan")->setValue (100); file->find ("rev")->setValue (0.4f); file->find ("prnd")->setValue (1); file->find ("size")->setValue (180); file->find ("scan")->setValue (0.2f); auto spect = r.addInternal (2, -1, "spect"); spect->find ("scale")->setValue (8); spect->find ("root")->setValue (9); spect->find ("gate")->setValue (-62); live->bypass = file->bypass = false; r.changed(); r.resetHistory();
    auto shot = [&] (const String& name, int w, int h, bool compact, Module* editor, float zoom = 1.0f, Module* crop = nullptr)
    {
        p->uiCompact = compact; (compact ? p->uiCompactW : p->uiWidth) = w; (compact ? p->uiCompactH : p->uiHeight) = h; Desk d (*p); if (editor) d.raf().toggleEditor (editor); pump (60); { Tape t (*p); for (int i = 0; i < 160; ++i) { t.go (3, beat, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); } }
        d.raf().repaint(); auto area = d.ed->getLocalBounds(); if (crop) if (auto* c = cardOf (d, crop)) area = d.ed->getLocalArea (c, c->getLocalBounds()).expanded (4).getIntersection (area); const auto im = d.ed->createComponentSnapshot (area, true, zoom); const File f = out.getChildFile (name + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); check (im.isValid(), name);
    };
    auto both = [&] (const String& suffix) { shot ("tur2-granulator-live" + suffix, 1280, 860, false, live.get()); shot ("tur2-granulator-sample" + suffix, 1280, 860, false, file.get()); shot ("tur2-granulator-kart" + suffix, 1280, 860, false, nullptr, 2.0f, file.get()); shot ("tur2-granulator-kart-live" + suffix, 1280, 860, false, nullptr, 2.0f, live.get()); shot ("tur2-spectral" + suffix, 1280, 860, false, spect.get()); shot ("tur2-spectral-kart" + suffix, 1280, 860, false, nullptr, 2.0f, spect.get()); };
    both ({}); shot ("tur2-granulator-yakin", 1280, 860, false, live.get(), 1.25f); shot ("tur2-granulator-dar", 1080, 640, false, file.get()); shot ("tur2-granulator-compact", 1200, 360, true, file.get()); shot ("tur2-kartlar-compact", 1200, 360, true, nullptr);
    const File lt = flLightTheme(); if (lt.existsAsFile()) { SharedResourcePointer<ThemeManager> tm; tm->set (ThemeManager::fromFile, lt); both ("-acik"); tm->set (ThemeManager::rafDark); }
    wav.deleteFile(); eqShots (out);
    // Rough edges: Delta badge and graph scale in two themes, Compressor in Compact
    p = make(); auto& k = p->rack; k.addInternal (0, -1, "dist"); auto comp = k.addInternal (0, -1, "comp"); comp->find ("mode")->setValue (1); comp->find ("thr")->setValue (-26); k.addInternal (1, -1, "erosion"); k.addInternal (1, -1, "multi"); k.addInternal (2, -1, "pitch"); auto look = [&] (const String& s) { comp->delta = true; shot ("tur2-genel" + s, 1280, 860, false, nullptr); shot ("tur2-compressor" + s, 1280, 860, false, nullptr, 2.5f, comp.get()); shot ("tur2-compact" + s, 1200, 360, true, nullptr); comp->delta = false; shot ("tur2-compact-dar" + s, 980, 330, true, nullptr); }; k.changed(); k.resetHistory(); look ({}); if (lt.existsAsFile()) { SharedResourcePointer<ThemeManager> tm; tm->set (ThemeManager::fromFile, lt); look ("-acik"); tm->set (ThemeManager::rafDark); }
}

//==============================================================================
// Pictures for the README and the web site; RAF_SCENES picks some of them (raf-proeq is proeq-v2-dark of round3shots, cut to 1920 x 891)
void siteShots (const String& dir)
{
    const File out (dir); out.createDirectory(); if (SystemStats::getEnvironmentVariable ("RAF_CLIP", {}).isNotEmpty()) hostBpm = 120; std::unique_ptr<RafProcessor> p; const auto want = StringArray::fromTokens (SystemStats::getEnvironmentVariable ("RAF_SCENES", {}), ",", {});
    auto wanted = [&] (const char* n) { return want.isEmpty() || want.contains (n); };
    using Vals = std::initializer_list<std::pair<const char*, float>>; using Sound = std::function<void (int64, double, float&, float&)>; using Hook = std::function<void (Desk&, int)>;
    const Sound drums = [] (int64 i, double q, float& l, float& r) { beat (i, q, l, r); };
    const Sound bass = [] (int64 i, double q, float& l, float& r) { float a = 0, b = 0; beat (i, q, a, b); const float s = 0.30f * tone (i, 110) + 0.16f * tone (i, 220) + 0.10f * tone (i, 330) + 0.05f * tone (i, 550), w = 0.05f * tone (i, 441); l = s + w + 0.05f * a; r = s - w + 0.05f * b; };
    auto set = [] (Node& n, Vals v) { for (auto& [id, x] : v) { auto* q = n.find (id); if (q == nullptr) { std::cout << "MISSING " << id << std::endl; continue; } q->setValue (x); } return n.id; };
    auto fx = [&] (int lane, const char* type, Vals v) { return set (*p->rack.addInternal (lane, -1, type), v); };
    auto mod = [&] (const char* type, Vals v) { return set (*p->rack.addModulator (type), v); };
    auto M = [] (int i) { return Rack::macroSourceId (i); };
    auto macros = [&] (std::vector<std::pair<const char*, float>> v) { for (int i = 0; i < (int) v.size(); ++i) { p->rack.macroNames[i] = v[(size_t) i].first; p->rack.macros->params[i]->setBase (v[(size_t) i].second); } };
    auto named = [&] (const char* n) { p->rack.presetName = n; p->rack.commit(); p->rack.resetHistory(); };
    auto shot = [&] (const String& name, Module* editor, int w, int h, float zoom, int cropH, const Sound& sound, Hook hook = {}, bool compact = false)
    {
        p->uiCompact = compact; (compact ? p->uiCompactW : p->uiWidth) = w; (compact ? p->uiCompactH : p->uiHeight) = h; Desk d (*p); if (editor) d.raf().toggleEditor (editor); pump (80);
        { Tape t (*p); for (int i = 0; i < 190; ++i) { if (hook) hook (d, i); t.go (3, sound, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); pump (12); } }
        if (SystemStats::getEnvironmentVariable ("RAF_CLIP", {}) == name)      // a video of the whole window: all macros move
        {
            Tape t (*p); for (int i = 0; i < 125; ++i) { t.go (3, sound, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); pump (1); } float from[8]; for (int i = 0; i < 8; ++i) from[i] = p->rack.macros->params[i]->base;
            recordClip (d, *d.ed, out.getChildFile (name + ".mp4"), 1.0f, 900000, [&] { t.go (3, sound, 0); }, [&] (double x) { for (int i = 0; i < 8; ++i) p->rack.macros->params[i]->setBase (jlimit (0.0f, 1.0f, from[i] + 0.3f * (float) std::sin (MathConstants<double>::twoPi * (x * (1 + i % 2) + (i & 2 ? 0.5 : 0.0))))); }); return;
        }
        d.raf().repaint(); auto area = d.ed->getLocalBounds(); if (cropH > 0) area = area.withHeight (cropH); const auto im = d.ed->createComponentSnapshot (area, true, zoom);
        const File f = out.getChildFile (name + ".png"); f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); check (im.isValid(), name); std::cout << "param " << name << " " << im.getWidth() << "x" << im.getHeight() << std::endl;
    };
    auto editing = [&] (const char* type, const char* name) { p = make(); auto m = p->rack.addInternal (0, -1, type); p->rack.presetName = name; return m; };

    if (wanted ("rack"))
    {
        p = make(); auto& r = p->rack; { auto q = r.addInternal (0, -1, "proeq"); bandOf (*q, 1, eq::lowCut, 32, 0, 0.707f); bandOf (*q, 2, eq::bell, 240, -4, 1.2f); bandOf (*q, 3, eq::highShelf, 5200, 3, 0.707f); }
        const int c = fx (0, "comp", { { "mode", 2 }, { "thr", -20 }, { "ratio", 3 }, { "gain", 4 } }), l = fx (1, "ladder", { { "cut", 620 }, { "res", 0.4f }, { "drive", 9 } }), d = fx (1, "dist", { { "type", 3 }, { "drive", 12 }, { "out", -6 } });
        const int t = fx (2, "tshape", { { "tpat", 5 }, { "vpat", 3 }, { "tmix", 0.6f } }); fx (2, "delay", { { "mix", 0.25f } }); const int v = fx (3, "reverb", { { "mix", 0.2f } }); fx (3, "limit", { { "gain", 7 } }); r.lane (0).link = true; r.lane (1).find ("gain")->setValue (-4); r.changed();
        const int s = mod ("steps", { { "div", 11 } }), e = mod ("env", { { "trig", 0 }, { "att", 4 }, { "dec", 220 }, { "sus", 0.35f } }), f = mod ("follow", {}), g = mod ("midi", { { "src", 1 } }), o = mod ("lfo", { { "mseg", 1 }, { "div", 8 } }); if (auto* x = dynamic_cast<Modulator*> (r.findNode (o))) if (x->mseg() != nullptr) x->mseg()->set (Mseg::preset (Mseg::pump));
        macros ({ { "Growl", 0.45f }, { "Grit", 0.35f }, { "Space", 0.3f }, { "Cutoff", 0.55f }, { "Squash", 0.4f }, { "Width", 0.5f }, { "Echo", 0.25f }, { "Time", 0.6f } });
        r.connect (o, l, "cut", 0.32f); r.connect (M (3), l, "cut", 0.25f); r.connect (M (0), l, "res", 0.3f); r.connect (e, d, "drive", 0.3f); r.connect (M (1), d, "drive", 0.3f); r.connect (s, t, "vmix", -0.4f); r.connect (M (7), t, "tmix", 0.3f); r.connect (M (2), v, "mix", 0.4f); r.connect (f, v, "decay", -0.25f); r.connect (g, v, "damp", 0.2f); r.connect (M (4), c, "thr", -0.25f);
        named ("Bass design"); shot ("raf-dark", nullptr, 1280, 800, 1.5f, 0, drums);
        if (const auto lt = flLightTheme(); lt.existsAsFile())
        {
            const auto keep = ThemeManager::flOverride; const File cur = File::getSpecialLocation (File::tempDirectory).getChildFile ("raf-test/fl-now/__current.flstheme"); cur.getParentDirectory().createDirectory(); lt.copyFileTo (cur); ThemeManager::flOverride = cur;
            SharedResourcePointer<ThemeManager> tm; tm->set (ThemeManager::syncFl, {}); shot ("raf-light", nullptr, 1280, 800, 1.5f, 0, drums); tm->set (ThemeManager::rafDark, {}); ThemeManager::flOverride = keep;
        }
    }
    if (wanted ("multiband"))
    {
        p = make(); auto& r = p->rack; r.setBands (4); r.split->find ("x1")->setValue (120); r.split->find ("x2")->setValue (850); r.split->find ("x3")->setValue (5200);
        fx (0, "comp", { { "mode", 1 }, { "thr", -22 }, { "ratio", 4 }, { "gain", 3 } }); fx (0, "stereo", { { "mono", 160 } }); const int d = fx (1, "dist", { { "type", 0 }, { "drive", 14 }, { "out", -5 } }); fx (1, "ladder", { { "cut", 2400 } }); const int c = fx (2, "chorus", { { "mix", 0.4f } }), v = fx (2, "reverb", { { "mix", 0.25f } }); const int e = fx (3, "erosion", { { "amt", 0.35f }, { "mode", 2 } }); fx (3, "trans", { { "att", 0.3f } });
        const int s = mod ("steps", { { "div", 14 } }), f = mod ("env", { { "dec", 180 } }), o = mod ("lfo", { { "div", 5 } }); macros ({ { "Dirt", 0.4f }, { "Width", 0.35f }, { "Air", 0.5f }, { "Room", 0.3f } });
        r.connect (o, r.split->id, "x2", 0.12f); r.connect (f, d, "drive", 0.25f); r.connect (s, e, "amt", 0.3f); r.connect (M (0), d, "drive", 0.3f); r.connect (M (1), c, "mix", 0.4f); r.connect (M (2), e, "amt", 0.3f); r.connect (M (3), v, "mix", 0.4f);
        named ("Four-band drums"); shot ("raf-multiband", nullptr, 1280, 800, 1.5f, 0, drums);
    }
    if (wanted ("modxy"))
    {
        p = make(); auto& r = p->rack; const int l = fx (0, "filter", { { "cut", 700 }, { "res", 0.35f } }), a = fx (1, "phaser", { { "mix", 0.5f } }), d = fx (1, "dist", { { "type", 7 }, { "drive", 10 }, { "out", -4 } }), n = fx (2, "delay", { { "mix", 0.3f } }), v = fx (3, "reverb", { { "mix", 0.25f } }); fx (0, "comp", { { "thr", -20 } });
        const int t = mod ("pitch", { { "min", 60 }, { "max", 1000 } }), s = mod ("steps", { { "div", 11 } }), o = mod ("lfo", { { "mseg", 1 }, { "div", 5 } }); if (auto* x = dynamic_cast<Modulator*> (r.findNode (o))) if (x->mseg() != nullptr) x->mseg()->set ({ { 0, 0.1f, 0.3f }, { 0.22f, 0.9f, -0.4f }, { 0.45f, 0.35f, 0 }, { 0.62f, 0.75f, 0.5f }, { 1, 0.1f, 0 } });
        macros ({ { "Cutoff", 0.62f }, { "Space", 0.44f }, { "Motion", 0.5f }, { "Heat", 0.35f } }); p->padX = 0; p->padY = 1;
        r.connect (o, l, "cut", 0.3f); r.connect (M (0), l, "cut", 0.25f); r.connect (t, l, "res", 0.25f); r.connect (s, d, "drive", 0.35f); r.connect (M (3), d, "drive", 0.25f); r.connect (M (2), a, "rate", 0.3f); r.connect (o, a, "center", 0.25f); r.connect (M (1), v, "mix", 0.4f); r.connect (M (1), n, "mix", 0.3f); r.connect (s, n, "fb", 0.2f);
        named ("Moving filter"); shot ("raf-mod-xy", nullptr, 1600, 860, 1.2f, 0, bass, [] (Desk& d, int i) { if (i == 0) { d.raf().setPad (true); d.raf().setScope (true); } });
    }
    if (wanted ("spectral"))
    {
        auto s = editing ("spect", "Scale lock"); set (*s, { { "scale", 2 }, { "root", 9 }, { "blur", 0.25f }, { "gate", -66 } }); p->rack.changed(); p->rack.resetHistory(); shot ("raf-spectral", s.get(), 1280, 800, 1.5f, 594, drums);
    }
    if (wanted ("granulator"))
    {
        auto g = editing ("grain", "Live cloud"); set (*g, { { "spray", 0.5f }, { "pos", 900 }, { "dens", 45 }, { "pan", 1.0f }, { "prnd", 0.7f }, { "size", 160 }, { "rev", 0.3f } }); p->rack.changed(); p->rack.resetHistory(); shot ("raf-granulator", g.get(), 1280, 800, 1.5f, 594, drums);
    }
    if (wanted ("dynamics"))
    {
        p = make(); auto& r = p->rack; const int a = fx (0, "comp", { { "mode", 1 }, { "thr", -13 }, { "ratio", 4 }, { "gain", 3 }, { "hpf", 90 } }); fx (0, "trans", { { "att", 0.3f } }); const int b = fx (1, "comp", { { "mode", 2 }, { "thr", -13 }, { "ratio", 3 }, { "gain", 3 } }); fx (1, "gate", { { "thr", -48 } }); const int c = fx (2, "multi", { { "depth", 0.35f } }); fx (2, "stereo", {}); const int l = fx (3, "limit", { { "gain", 1 }, { "ceil", -1 } }); fx (3, "gain", {}); r.lane (0).link = true; r.changed();
        const int e = mod ("follow", {}), o = mod ("env", { { "dec", 240 } }); macros ({ { "Smash", 0.45f }, { "Level", 0.4f }, { "OTT", 0.35f }, { "Loud", 0.5f } }); r.connect (M (0), a, "thr", -0.25f); r.connect (M (1), b, "thr", -0.25f); r.connect (M (2), c, "depth", 0.4f); r.connect (M (3), l, "gain", 0.2f); r.connect (e, c, "up", -0.3f); r.connect (o, a, "mix", -0.2f);
        named ("Parallel glue"); shot ("raf-dynamics", nullptr, 1280, 800, 1.5f, 594, drums);
    }
    if (wanted ("scope"))
    {
        p = make(); auto& r = p->rack; const int l = fx (0, "ladder", { { "cut", 1600 }, { "res", 0.2f }, { "drive", 8 } }); fx (0, "comp", { { "mode", 1 }, { "thr", -24 }, { "gain", 3 } }); const int c = fx (1, "chorus", { { "mix", 0.45f } }); fx (1, "stereo", { { "mono", 120 }, { "width", 1.3f } }); const int d = fx (2, "dist", { { "type", 7 }, { "drive", 9 }, { "out", -3 } }); fx (2, "reverb", { { "mix", 0.12f } }); r.master->find ("prot")->setValue (2);
        const int e = mod ("follow", {}), o = mod ("lfo", { { "div", 5 } }); macros ({ { "Cutoff", 0.5f }, { "Wide", 0.4f }, { "Warm", 0.35f } }); r.connect (o, l, "cut", 0.15f); r.connect (M (0), l, "cut", 0.2f); r.connect (M (1), c, "mix", 0.4f); r.connect (M (2), d, "drive", 0.3f); r.connect (e, d, "bias", 0.2f);
        named ("Mono-safe bass"); p->scopeMode = 0; shot ("raf-scope-delta", nullptr, 1280, 800, 1.5f, 594, bass, [&r] (Desk& k, int i) { if (i == 0) k.raf().setScope (true); if (i == 145) for (auto* b : k.all<TextButton>()) if (b->getButtonText() == "Match" && b->onClick) { b->onClick(); break; } if (i == 180) r.delta = true; }); r.delta = false;
    }
    if (wanted ("patches"))
    {
        p = make(); Presets::loadFactory (p->rack, PatchLibrary::factoryIndex ("Vocal Halo")); p->rack.resetHistory();
        shot ("raf-patches", nullptr, 1280, 800, 1.5f, 594, drums, [&] (Desk& d, int i) { if (i == 0) for (auto* b : d.all<TextButton>()) if (b->getButtonText() == p->rack.presetName && b->onClick) { b->onClick(); break; } });
        p = make(); { fx (0, "comp", { { "mode", 2 }, { "thr", -18 }, { "gain", 2 } }); const int f = fx (0, "ladder", { { "cut", 900 }, { "res", 0.35f } }), d = fx (0, "delay", { { "mix", 0.25f } }); fx (1, "reverb", { { "mix", 0.3f } }); fx (1, "chorus", {}); fx (2, "limit", {}); p->rack.lane (0).link = true; p->rack.changed(); const int o = mod ("lfo", { { "div", 5 } }); macros ({ { "Cutoff", 0.5f }, { "Echo", 0.35f }, { "Room", 0.3f } }); p->rack.connect (o, f, "cut", 0.25f); p->rack.connect (M (0), f, "cut", 0.2f); p->rack.connect (M (1), d, "mix", 0.3f); named ("Moving echo"); } shot ("raf-compact", nullptr, 1200, 360, 1.6f, 0, drums, {}, true);
    }
}
