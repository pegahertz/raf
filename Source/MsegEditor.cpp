#include "MsegEditor.h"

using namespace juce;

Rectangle<float> MsegEditor::plot() const { auto r = getLocalBounds().toFloat().reduced (6, 6).withTrimmedRight (gutter); return r.withTrimmedBottom (getHeight() >= 60 ? 9.0f : 0.0f); }
Point<float> MsegEditor::pos (float x, float y) const { const auto p = plot(); return { p.getX() + x * p.getWidth(), fromTop ? p.getY() + y * p.getHeight() : p.getBottom() - y * p.getHeight() }; }
float MsegEditor::levelAt (float sy) const { const auto p = plot(); const float v = jlimit (0.0f, 1.0f, (p.getBottom() - sy) / jmax (1.0f, p.getHeight())); return fromTop ? 1 - v : v; }
float MsegEditor::xAt (float sx) const { const auto p = plot(); return jlimit (0.0f, 1.0f, (sx - p.getX()) / jmax (1.0f, p.getWidth())); }
float MsegEditor::snapLevel (float y, bool free) const
{
    if (const int g = curve().grid; gridLevels && g > 0) return free ? y : std::round (y * (float) g) / (float) g; for (float m : { 0.0f, 0.5f, 1.0f }) if (std::abs (y - m) * plot().getHeight() < 3.5f) return m; return y;
}
Point<float> MsegEditor::handle (int i) const { const auto& v = shape(); const auto &a = v[(size_t) i], &b = v[(size_t) i + 1]; return pos ((a.x + b.x) * 0.5f, a.y + (b.y - a.y) * Mseg::warp (0.5f, a.bend)); }
Rectangle<int> MsegEditor::column (float x) const { return Rectangle<float> (x - 8, 0, 16, (float) getHeight()).getSmallestIntegerContainer().getIntersection (getLocalBounds()); }

//============================================================================== drawing
void MsegEditor::paintGrid (Graphics& g, Rectangle<int> box, int n, const StringArray& t) const
{
    const auto r = box.toFloat(), p = plot(); const int beat = jmax (1, n / 4); g.setColour (col::line); g.fillRoundedRectangle (r, 4);
    for (int i = 1; i < 4; i += 2) { g.setColour (col::text.withAlpha (0.035f)); g.fillRect (Rectangle<float> (p.getX() + (float) i * p.getWidth() * 0.25f, p.getY(), p.getWidth() * 0.25f, p.getHeight())); }
    for (int i = 0; i <= n; ++i) { g.setColour (col::text.withAlpha (i % beat == 0 ? 0.13f : 0.045f)); g.fillRect (p.getX() + (float) i * p.getWidth() / (float) n - 0.5f, p.getY(), 1.0f, p.getHeight()); }
    if (p.getBottom() < r.getBottom() - 10) { g.setFont (monoFont (8.0f)); g.setColour (col::dim); for (int i = 0; i < jmin (4, t.size()); ++i) g.drawText (t[i], Rectangle<float> (p.getX() + 1 + (float) i * p.getWidth() * 0.25f, p.getBottom() + 3, 40, 10), Justification::centredLeft, false); }
}
// Piecewise, with sharp corners
Path MsegEditor::line() const
{
    const auto& v = shape(); const auto p = plot(); Path l; l.startNewSubPath (pos (0, v[0].y));
    for (size_t i = 0; i + 1 < v.size(); ++i) { const float w = v[i + 1].x - v[i].x; const int k = std::abs (v[i].bend) < 0.002f || w < 0.001f ? 1 : jlimit (8, 48, (int) (w * p.getWidth() / 3)); for (int j = 1; j <= k; ++j) { const float t = (float) j / (float) k; l.lineTo (pos (v[i].x + w * t, v[i].y + (v[i + 1].y - v[i].y) * Mseg::warp (t, v[i].bend))); } } return l;
}
void MsegEditor::paintLine (Graphics& g, const Path& l, Colour c) const { g.setColour (c.withAlpha (0.20f)); g.strokePath (l, PathStrokeType (4.2f, PathStrokeType::curved)); g.setColour (c); g.strokePath (l, PathStrokeType (1.7f, PathStrokeType::curved, PathStrokeType::rounded)); }
void MsegEditor::paintHandles (Graphics& g, Colour c) const
{
    const auto& v = shape(); const auto p = plot(); for (int i = 0; i + 1 < (int) v.size(); ++i) { const auto &a = v[(size_t) i], &b = v[(size_t) i + 1]; if ((b.x - a.x) * p.getWidth() < 16 || std::abs (b.y - a.y) < 0.01f) continue; const bool hot = hover == Hit { bend, i } || held == Hit { bend, i }; const auto q = handle (i); const float s = hot ? 4.0f : 2.8f; g.setColour (col::line); g.fillEllipse (q.x - s, q.y - s, 2 * s, 2 * s); g.setColour (hot ? col::text : c.interpolatedWith (col::text, 0.35f)); g.drawEllipse (q.x - s, q.y - s, 2 * s, 2 * s, 1.2f); }
    const float base = v.size() > 24 && p.getWidth() < 320 ? 2.2f : 3.6f; for (int i = 0; i < (int) v.size(); ++i) { const bool hot = hover == Hit { point, i } || held == Hit { point, i }; const auto q = pos (v[(size_t) i].x, v[(size_t) i].y); const float s = hot ? 5.0f : base; if (hot) { g.setColour (c.withAlpha (0.3f)); g.fillEllipse (q.x - 8, q.y - 8, 16, 16); } g.setColour (col::line); g.fillEllipse (q.x - s - 1.2f, q.y - s - 1.2f, 2 * s + 2.4f, 2 * s + 2.4f); g.setColour (hot ? col::text : c.interpolatedWith (col::text, 0.6f)); g.fillEllipse (q.x - s, q.y - s, 2 * s, 2 * s); }
}
void MsegEditor::paintHead (Graphics& g, Colour c, float x, float y) const { const auto p = plot(); g.setColour (col::text.withAlpha (0.30f)); g.fillRect (x - 0.5f, p.getY(), 1.0f, p.getHeight()); g.setColour (c.withAlpha (0.35f)); g.fillEllipse (x - 6, y - 6, 12, 12); g.setColour (c.interpolatedWith (col::text, 0.8f)); g.fillEllipse (x - 3, y - 3, 6, 6); }

//============================================================================== editing
MsegEditor::Hit MsegEditor::hitAt (Point<float> m) const
{
    if (! editable()) return {}; const auto& v = shape(); Hit h; float best = 9.0f; for (int i = 0; i < (int) v.size(); ++i) if (const float d = m.getDistanceFrom (pos (v[(size_t) i].x, v[(size_t) i].y)); d < best) { best = d; h = { point, i }; } if (h.part != none) return h;
    best = 8.0f; for (int i = 0; i + 1 < (int) v.size(); ++i) { const auto &a = v[(size_t) i], &b = v[(size_t) i + 1]; if ((b.x - a.x) * plot().getWidth() < 16 || std::abs (b.y - a.y) < 0.01f) continue; if (const float d = m.getDistanceFrom (handle (i)); d < best) { best = d; h = { bend, i }; } } return h;
}
void MsegEditor::setHover (Hit h) { if (h == hover) return; hover = h; setMouseCursor (h.part == point ? MouseCursor::DraggingHandCursor : h.part == bend ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor); repaint(); }
void MsegEditor::mouseMove (const MouseEvent& e) { setHover (hitAt (e.position)); }
void MsegEditor::mouseExit (const MouseEvent&) { setHover ({}); }
void MsegEditor::apply (Mseg::Points v) { curve().set (std::move (v)); refresh(); repaint(); }
void MsegEditor::erase (int i) { if (i <= 0 || i + 1 >= (int) shape().size()) return; beginEdit(); auto v = curve().get(); v.erase (v.begin() + i); hover = held = {}; apply (std::move (v)); ui.rack.commit(); }

void MsegEditor::mouseDown (const MouseEvent& e)
{
    held = {}; moved = false; if (e.mods.isPopupMenu()) { buildMenu (e.position).showMenuAsync (PopupMenu::Options()); return; } held = hitAt (e.position); before = shape(); if (held.part != none) repaint();
}
void MsegEditor::mouseDrag (const MouseEvent& e)
{
    if (held.part == none || before.size() != shape().size() || (! moved && e.getDistanceFromDragStart() < 2)) return; if (! moved) { moved = true; beginEdit(); } auto v = curve().get(); const auto i = (size_t) held.i; const float y = levelAt (e.position.y);
    if (held.part == bend) { const float a = v[i].y, d = v[i + 1].y - a; if (std::abs (d) < 0.001f) return; v[i].bend = Mseg::bendFor ((y - a) / d); if (std::abs (v[i].bend) < 0.03f) v[i].bend = 0; }
    else
    {
        // The level snaps to 0, middle and 1 (to the grid in a Time curve); the position stays between its neighbours, both ends stay in place
        v[i].y = snapLevel (y, e.mods.isShiftDown()); if (i > 0 && i + 1 < v.size()) { float x = xAt (e.position.x); if (! e.mods.isShiftDown()) x = curve().snap (x); v[i].x = jlimit (v[i - 1].x, v[i + 1].x, x); }
    }
    apply (std::move (v));
}
void MsegEditor::mouseUp (const MouseEvent&) { if (held.part == none) return; held = {}; repaint(); ui.rack.commit(); }
void MsegEditor::mouseDoubleClick (const MouseEvent& e)
{
    if (! editable() || e.mods.isPopupMenu()) return; const auto h = hitAt (e.position); held = {};
    if (h.part == point) { erase (h.i); return; } if (h.part == none && shape().size() >= (size_t) Mseg::maxPoints) return; beginEdit(); auto v = curve().get();
    if (h.part == bend) v[(size_t) h.i].bend = 0;
    else
    {
        float x = xAt (e.position.x); if (! e.mods.isShiftDown()) x = curve().snap (x); x = jlimit (0.001f, 0.999f, x); const float y = levelAt (e.position.y);
        size_t i = 1; while (i + 1 < v.size() && v[i].x <= x) ++i; v.insert (v.begin() + (long) i, { x, gridLevels ? snapLevel (y, e.mods.isShiftDown()) : y, 0 });
    }
    hover = {}; apply (std::move (v)); ui.rack.commit();
}
PopupMenu MsegEditor::gridMenu()
{
    PopupMenu m; const Component::SafePointer<MsegEditor> s (this); for (int g : { 4, 8, 16, 0 }) m.addItem (gridName (g), true, curve().grid == g, [s, g] { if (s) { s->curve().grid = g; s->refresh(); s->ui.rack.commit(); } }); return m;
}
