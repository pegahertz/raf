#include "LfoView.h"

using namespace juce;

LfoView::LfoView (Ui& u, Modulator& m) : MsegEditor (u), mod (m), keep (&m), drawn (m.find ("mseg")), uni (m.find ("uni")), phase (m.find ("phase")), shapeP (m.find ("shape")) { refresh(); }

void LfoView::refresh()
{
    float s = shapeP->base * 3 + phase->base * 5 + uni->base * 7 + drawn->base * 11 + (float) curve().grid * 13; if (custom()) for (auto& p : shape()) s = s * 1.37f + p.x * 3.1f + p.y * 5.3f + p.bend * 7.7f;
    float hx = -1, hy = 0;
    if (mod.connected)
    {
        float x = mod.phaseUi.load(); const bool random = ! custom() && shapeP->def.toValue (shapeP->base) >= 5; if (custom()) { x += phase->base; x -= std::floor (x); }
        const float v = random ? (uni->base >= 0.5f ? mod.out.load() * 2 - 1 : mod.out.load()) : custom() ? curve().valueAt (x) * 2 - 1 : mod.shapeAt (x); const auto q = pos (x, jlimit (0.0f, 1.0f, 0.5f + 0.5f * v)); hx = q.x; hy = q.y;
    }
    if (! exactlyEqual (s, shown)) { shown = s; headX = hx; headY = hy; setTooltip (custom() ? "Double-click: add / remove a point.  Drag: move.  Small handle: bend the curve.  Shift: no snap.  Right-click: shapes" : "Right-click: draw your own shape"); repaint(); return; }
    if (std::abs (hx - headX) < 0.4f && std::abs (hy - headY) < 0.4f) return;
    for (float x : { headX, hx }) if (x >= 0) repaint (column (x)); headX = hx; headY = hy;
}

void LfoView::still (Graphics& g, Rectangle<int> box) const
{
    const auto p = plot(); const auto c = col::source (ui.rack, mod.id); const bool own = custom(), bipolar = uni->base < 0.5f; paintGrid (g, box, own && curve().grid > 0 ? curve().grid : 16, { "0", "1/4", "1/2", "3/4" });
    for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) { const bool axis = bipolar ? v == 0.5f : v == 0.0f; g.setColour (col::text.withAlpha (axis ? 0.32f : 0.075f)); g.fillRect (p.getX(), pos (0, v).y - 0.5f, p.getWidth(), 1.0f); }

    // Ready-made waves are sampled at half pixels
    Path l; if (own) l = line(); else { const int N = jmax (2, (int) (p.getWidth() * 2)); for (int i = 0; i <= N; ++i) { const float x = (float) i / (float) N; const auto q = pos (x, 0.5f + 0.5f * mod.shapeAt (jmin (0.99999f, x))); if (i == 0) l.startNewSubPath (q); else l.lineTo (q); } }
    const float base = pos (0, bipolar ? 0.5f : 0.0f).y; Path fill (l); fill.lineTo (p.getRight(), base); fill.lineTo (p.getX(), base); fill.closeSubPath();
    ColourGradient gr (c.withAlpha (0.30f), 0, p.getY(), c.withAlpha (bipolar ? 0.30f : 0.03f), 0, p.getBottom(), false); if (bipolar) gr.addColour (0.5, c.withAlpha (0.03f)); g.setGradientFill (gr); g.fillPath (fill); paintLine (g, l, c); if (own) paintHandles (g, c);
}

void LfoView::paint (Graphics& g)
{
    const auto c = col::source (ui.rack, mod.id); Key key; key << c << col::line << col::text << col::dim << shapeP->base.load() << phase->base.load() << uni->base.load() << drawn->base.load() << curve().grid << (int) hover.part << hover.i << (int) held.part << held.i; if (custom()) for (auto& p : shape()) key << p.x << p.y << p.bend;
    im.draw (g, getLocalBounds(), key, [this] (Graphics& q) { still (q, getLocalBounds()); }); if (headX >= 0) paintHead (g, c, headX, headY);
}

void LfoView::setCustom() { if (custom()) return; if (drawn->onUserToggle) drawn->onUserToggle(); drawn->setBase (1); }
PopupMenu LfoView::buildMenu (Point<float> at)
{
    PopupMenu m; const Component::SafePointer<LfoView> s (this);
    if (! custom()) { m.addItem ("Edit as Custom (MSEG)", [s] { if (s) { s->setCustom(); s->ui.rack.commit(); } }); m.addSeparator(); }
    else if (const auto h = hitAt (at); h.part == point && h.i > 0 && h.i + 1 < (int) shape().size()) { m.addItem ("Delete point", [s, i = h.i] { if (s) s->erase (i); }); m.addSeparator(); }
    for (int i = 0; i < Mseg::numMenuPresets; ++i) m.addItem (Mseg::presetName (i), [s, i] { if (! s) return; s->setCustom(); s->apply (Mseg::preset (i)); s->ui.rack.commit(); });
    m.addSeparator(); m.addSubMenu ("Grid Snap", gridMenu()); return m;
}