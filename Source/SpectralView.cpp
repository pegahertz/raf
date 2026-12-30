#include "SpectralView.h"
#include "LiveViews.h"

using namespace juce;

static float hertz (float note) { return 440.0f * std::exp2 ((note - 69) / 12); }
static bool blackKey (int note) { const int k = note % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }

SpectralView::SpectralView (Ui& u, Spectral& x, bool big) : ui (u), s (x), keep (&x), large (big)
{
    setTooltip (large ? "Drag the line: gate (double-click: off).  Click a key: root note.  Right-click: scale, root, freeze" : "Drag the line: gate (double-click: off).  Right-click: scale, root, freeze"); if (large) setOpaque (true); else { addAndMakeVisible (expand); expand.onClick = [this] { if (ui.expand) ui.expand (&s); }; }
}
void SpectralView::resized() { expand.setBounds (getWidth() - 20, 2, 18, 18); key = 0; }
int SpectralView::scaleNow() const { auto& p = *s.params[Spectral::scale]; return roundToInt (p.def.toValue (p.live.load())); }
int SpectralView::rootNow() const { auto& p = *s.params[Spectral::root]; return roundToInt (p.def.toValue (p.live.load())); }
bool SpectralView::frozen() const { return s.params[Spectral::freeze]->live.load() >= 0.5f; }
Rectangle<float> SpectralView::plot() const { const auto r = getLocalBounds().toFloat(); return large ? r.reduced (10, 8).withTrimmedBottom (28) : r.reduced (3, 3); }
Rectangle<float> SpectralView::keys() const { const auto p = plot(); return large ? Rectangle<float> (p.getX(), p.getBottom() + 3, p.getWidth(), 12) : Rectangle<float>(); }
int SpectralView::noteAt (float x) const { const auto p = plot(); return low + jlimit (0, bars - 1, (int) ((x - p.getX()) / jmax (1.0f, p.getWidth()) * bars)); }
float SpectralView::gateY() const { auto& p = *s.params[Spectral::gate]; const auto r = plot(); return r.getBottom() - r.getHeight() * jlimit (0.0f, 1.0f, (p.def.toValue (p.live.load()) - floorDb) / -floorDb); }
String SpectralView::noteText (int n) const { static const auto names = ScaleLock::rootNames(); return names[n % 12] + String (n / 12 - 1); }

//------------------------------------------------------------------------------ measurement
// In the bass the columns are denser than the bins. A Hann peak is a parabola in the log domain: the one through the stronger of x's two neighbours puts the peak on the right note
static float between (const std::atomic<float>* t, float x)
{
    auto at = [t] (int i) { return std::log2 (t[i].load (std::memory_order_relaxed) + 1.0e-20f); };
    x = jlimit (1.0f, (float) Spectral::B - 3, x); int k = (int) x; if (k < 2 || at (k + 1) > at (k)) ++k;
    const float u = x - (float) k, lo = at (k - 1), ce = at (k), hi = at (k + 1); return std::exp2 (ce + 0.5f * u * (hi - lo) + 0.5f * u * u * (hi + lo - 2 * ce));
}
bool SpectralView::measure()
{
    s.feed.store ((int) (s.sr * 0.25), std::memory_order_relaxed); const auto now = s.seq.load (std::memory_order_acquire); const bool fresh = now != seen; seen = now; idle = fresh ? 0 : idle + 1; const bool live = idle < 6 && ! s.bypass; constexpr int B = Spectral::B; constexpr float full = 1.0f / ((float) Spectral::N / 4 * (float) Spectral::N / 4);
    const float perHz = (float) Spectral::N / (float) s.sr, lock = s.lockUi.load(), split = 2500; const int scale = scaleNow(), root = rootNow(); float moved = 0;
    for (int i = 0; i < bars; ++i)
    {
        const float f = hertz ((float) (low + i)), a = f * 0.97153f * perHz, b = jmin (f * 1.02930f * perHz, (float) B - 1); float target[2] {};
        if (live && f < s.sr * 0.5) for (int c = 0; c < 2; ++c)
        {
            auto* t = c == 0 ? s.tapIn : s.tapOut; float p = 0;
            if (b - a < 1) p = between (t, f * perHz); else for (int k = (int) std::ceil (a); k <= (int) b; ++k) p = jmax (p, t[k].load (std::memory_order_relaxed));
            if (c == 1 && lock > 0 && f < split) { p = target[0] > 0 ? std::exp2 ((target[0] * -floorDb + floorDb) * 0.33219f) / full * (1 - lock) * (1 - lock) : 0.0f; if (ScaleLock::allows (scale, root, low + i)) p = jmax (p, s.note[low + i].load (std::memory_order_relaxed) * lock * lock / 1.5f); }      // notes denser than the bins: the lock's own measurement
            target[c] = jlimit (0.0f, 1.0f, (10 * std::log10 (p * full + 1.0e-12f) - floorDb) / -floorDb);
        }
        for (int c = 0; c < 2; ++c) { float& l = shown[c][i]; const float n = target[c] > l ? l + (target[c] - l) * 0.7f : jmax (target[c], l - 0.03f); moved = jmax (moved, std::abs (n - l)); l = n; }
    }
    return moved > 0.002f;
}
void SpectralView::refresh()
{
    if (! onScreen (*this)) return; const bool moved = measure(); Key k; k << gateY() << (frozen() ? 1 : 0) << scaleNow() << rootNow() << s.lockUi.load() << hover << (overLine ? 1 : 0) << (held ? 1 : 0); if (moved || k.h != key) { key = k.h; repaint(); }
}

//------------------------------------------------------------------------------ drawing
void SpectralView::still (Graphics& g) const
{
    const auto r = getLocalBounds().toFloat(), p = plot(), kb = keys(); if (large) g.fillAll (col::panel); g.setColour (col::line); g.fillRoundedRectangle (r, 4); g.setFont (monoFont (9.0f)); const int scale = scaleNow(), root = rootNow(); const auto accent = col::category ("Time");
    for (int d = -72; d < 0; d += 18) { const float y = p.getBottom() - p.getHeight() * ((float) d - floorDb) / -floorDb; g.setColour (col::text.withAlpha (0.055f)); g.fillRect (p.getX(), y - 0.5f, p.getWidth(), 1.0f); if (large) { g.setColour (col::dim); g.drawText (String (d), Rectangle<float> (p.getRight() - 28, y - 11, 26, 10), Justification::centredRight, false); } }
    if (scale == 0) for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f }) { const float x = xOf (69 + 12 * std::log2 (f / 440)); g.setColour (col::text.withAlpha (0.08f)); g.fillRect (x - 0.5f, p.getY(), 1.0f, p.getHeight()); }
    const float w = p.getWidth() / bars; for (int i = 0; i < bars; ++i)
    {
        const int n = low + i; const bool in = scale > 0 && ScaleLock::allows (scale, root, n), base = in && n % 12 == root; if (in) { g.setColour (accent.withAlpha (base ? 0.26f : 0.10f)); g.fillRect (p.getX() + (float) i * w, p.getY(), w, p.getHeight()); }      // vertical guide of the allowed notes
        if (large) { g.setColour (in ? accent.withAlpha (base ? 1.0f : 0.6f) : col::text.withAlpha (blackKey (n) ? 0.05f : 0.16f)); g.fillRoundedRectangle (kb.getX() + (float) i * w + 0.5f, kb.getY(), jmax (1.0f, w - 1), kb.getHeight(), 1.5f); if (n % 12 == (scale > 0 ? root : 0)) { g.setColour (col::dim); g.drawText (noteText (n), Rectangle<float> (xOf ((float) n) - 16, kb.getBottom() + 1, 32, 11), Justification::centred, false); } }
    }
}
void SpectralView::paint (Graphics& g)
{
    const int scale = scaleNow(), root = rootNow(); Key k; k << scale << root << col::line << col::text << col::dim << col::panel << col::category ("Time"); back.draw (g, getLocalBounds(), k, [this] (Graphics& q) { still (q); });
    const auto p = plot(); const auto accent = frozen() ? col::macro : col::category ("Time"); const float w = p.getWidth() / bars, gap = w > 6 ? 2.0f : w > 2.4f ? 0.8f : 0.0f; RectangleList<float> in, on, off;
    for (int i = 0; i < bars; ++i) { auto bar = [&] (float v) { return Rectangle<float> (p.getX() + (float) i * w + gap * 0.5f, p.getBottom() - v * p.getHeight(), w - gap, v * p.getHeight()); }; if (const float v = shown[0][i]; v > 0.004f) in.addWithoutMerging (bar (v)); if (const float v = shown[1][i]; v > 0.004f) (scale == 0 || ScaleLock::allows (scale, root, low + i) ? on : off).addWithoutMerging (bar (v)); }
    g.setColour (col::text.withAlpha (0.13f)); g.fillRectList (in); g.setColour (accent.withAlpha (0.30f)); g.fillRectList (off); g.setColour (accent.withAlpha (0.85f)); g.fillRectList (on);

    // Gate: components under the line are reduced
    const float y = gateY(); const bool open = y > p.getBottom() - 0.5f, hot = held || overLine; if (! open) { g.setColour (col::line.withAlpha (0.45f)); g.fillRect (p.withTop (y)); } g.setColour (hot ? col::text : col::text.withAlpha (open ? 0.35f : 0.75f)); if (! open || hot) g.fillRect (p.getX(), y - 0.5f, p.getWidth(), hot ? 1.5f : 1.0f); { const float x = p.getRight(), n = large ? 6.0f : 4.5f; Path t; t.addTriangle (x, y - n, x, y + n, x - n * 1.4f, y); g.fillPath (t); }

    String top, side; const auto& gp = *s.params[Spectral::gate]; if (frozen()) top = "FROZEN"; if (held || overLine) side = open && ! held ? String ("Gate off") : "Gate " + gp.def.text (gp.base); else if (large && hover >= 0) side = noteText (hover) + "  " + (hertz ((float) hover) >= 1000 ? String (hertz ((float) hover) / 1000, 2) + " kHz" : String (hertz ((float) hover), 1) + " Hz"); else if (! large && scale > 0) side = ScaleLock::rootNames()[root] + " " + ScaleLock::scaleNames()[scale];
    if (const auto area = getLocalBounds().reduced (large ? 14 : 6, large ? 9 : 3).withTrimmedRight (large ? 30 : 18).withHeight (large ? 16 : 13); (top + side).isNotEmpty() && ! area.isEmpty())
    {
        Key q; q << top.hashCode() << side.hashCode() << col::text << col::line << col::macro; note.draw (g, area, q, [&] (Graphics& c)
        {
            const auto f = monoFont (large ? 11.0f : 9.5f); c.setFont (f); float x = 0; auto label = [&] (const String& t, Colour ink) { if (t.isEmpty()) return; const Rectangle<float> box (x, 0, jmin ((float) area.getWidth() - x, GlyphArrangement::getStringWidth (f, t) + 8), (float) area.getHeight()); c.setColour (col::line.withAlpha (0.78f)); c.fillRoundedRectangle (box, 3); c.setColour (ink); c.drawText (t, box.reduced (4, 0), Justification::centredLeft, true); x = box.getRight() + 4; }; label (top, col::macro); label (side, col::text);
        });
    }
}

//------------------------------------------------------------------------------ mouse
bool SpectralView::onGate (Point<float> m) const { return plot().expanded (4, 0).withTrimmedBottom (-6).contains (m) && std::abs (m.y - gateY()) < (large ? 7.0f : 5.0f); }
void SpectralView::setGate (float y) { const auto r = plot(); s.params[Spectral::gate]->setValue (jlimit (floorDb, 0.0f, floorDb * (1 - (r.getBottom() - (y - grab)) / jmax (1.0f, r.getHeight())))); refresh(); }
void SpectralView::pick (int param, int value) { auto& p = *s.params[param]; p.setByUser (p.def.toNorm ((float) value)); ui.rack.commit(); refresh(); }
void SpectralView::mouseMove (const MouseEvent& e) { const bool line = onGate (e.position); const int n = plot().getUnion (keys()).contains (e.position) ? noteAt (e.position.x) : -1; if (line != overLine || n != hover) { overLine = line; hover = n; setMouseCursor (line ? MouseCursor::UpDownResizeCursor : large && keys().contains (e.position) ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor); refresh(); } }
void SpectralView::mouseExit (const MouseEvent&) { overLine = false; hover = -1; refresh(); }
void SpectralView::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { menu().showMenuAsync (PopupMenu::Options()); return; } auto& gp = *s.params[Spectral::gate];
    if (large && keys().expanded (0, 3).contains (e.position)) { if (scaleNow() > 0) pick (Spectral::root, noteAt (e.position.x) % 12); return; }
    if (! onGate (e.position)) return; if (e.getNumberOfClicks() > 1) { gp.setByUser (gp.def.toNorm (floorDb)); ui.rack.commit(); refresh(); return; } held = true; grab = e.position.y - gateY(); gp.gesture (true); refresh();
}
void SpectralView::mouseDrag (const MouseEvent& e) { if (held && e.getDistanceFromDragStart() > 0) setGate (e.position.y); }
void SpectralView::mouseUp (const MouseEvent&) { if (! held) return; held = false; s.params[Spectral::gate]->gesture (false); ui.rack.commit(); refresh(); }
PopupMenu SpectralView::menu()
{
    PopupMenu m, scales, roots; const Component::SafePointer<SpectralView> v (this); const int scale = scaleNow(), root = rootNow(); const auto sn = ScaleLock::scaleNames(), rn = ScaleLock::rootNames(); auto put = [v] (int p, int i) { return [v, p, i] { if (v) v->pick (p, i); }; };
    for (int i = 0; i < sn.size(); ++i) scales.addItem (sn[i], true, i == scale, put (Spectral::scale, i)); for (int i = 0; i < 12; ++i) roots.addItem (rn[i], true, i == root, put (Spectral::root, i)); m.addSubMenu ("Scale lock", scales); m.addSubMenu ("Root", roots, scale > 0); m.addItem ("Freeze", true, frozen(), put (Spectral::freeze, frozen() ? 0 : 1)); m.addItem ("Gate off", put (Spectral::gate, (int) floorDb));
    if (! large) { m.addSeparator(); m.addItem ("Open large editor", [v] { if (v && v->ui.expand) v->ui.expand (&v->s); }); } return m;
}

//============================================================================== large editor
SpectralEditor::SpectralEditor (Ui& u, Module::Ptr m) : ModuleEditor (u, m), view (u, static_cast<Spectral&> (*m), true),
    rows (u, *m, { { "Spectrum", { Spectral::freeze, Spectral::blur, Spectral::gate, Spectral::tilt } }, { "Pitch", { Spectral::shift, Spectral::prism, Spectral::formant } }, { "Scale lock", { Spectral::scale, Spectral::root, Spectral::lock } }, { "Out", { Spectral::mixp } } }, col::category ("Time")), s (static_cast<Spectral&> (*m))
{
    addAndMakeVisible (view); addAndMakeVisible (rows); rows.onChange = [this] { resized(); };
}
void SpectralEditor::update() { rows.update(); view.refresh(); }
String SpectralEditor::info() const { auto at = [this] (int i) { auto& p = *s.params[i]; return p.def.toValue (p.base); }; const int k = roundToInt (at (Spectral::scale)); return k == 0 ? "No scale lock, " + String (s.latency()) + " samples" : ScaleLock::rootNames()[roundToInt (at (Spectral::root))] + " " + ScaleLock::scaleNames()[k] + ", lock " + String (roundToInt (at (Spectral::lock) * 100)) + "%"; }
void SpectralEditor::layout (Rectangle<int>, Rectangle<int> r) { rows.setBounds (r.removeFromBottom (rows.heightFor (r.getWidth(), r.getHeight() - 90))); r.removeFromBottom (4); view.setBounds (r); }
