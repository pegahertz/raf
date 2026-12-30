#include "TimeShaperView.h"

using namespace juce;

ShaperCurve::ShaperCurve (Ui& u, TimeShaper& t, int which, bool big) : MsegEditor (u), ts (t), keep (&t), w (which), large (big)
{
    fromTop = gridLevels = which == TimeShaper::time; gutter = big ? 48.0f : 0.0f;
    setTooltip (which == TimeShaper::time ? "Time: top = live sound, lower = further back.  Double-click: add / remove a point.  Small handle: bend.  Shift: no snap.  Right-click: patterns" : "Volume over the loop.  Double-click: add / remove a point.  Small handle: bend.  Shift: no snap.  Right-click: patterns");
}
void ShaperCurve::refresh()
{
    if (getPeer() != nullptr && ! isShowing()) return; Key k; k << ts.length (w) << (ts.custom (w) ? 1 : 0) << curve().grid; for (auto& p : shape()) k << p.x << p.y << p.bend;
    float hx = -1, hy = 0; if (const float x = ts.phase[w].load(); x >= 0 && ! ts.bypass) { const auto& v = shape(); const auto q = pos (x, jlimit (0.0f, 1.0f, Mseg::value (v.data(), (int) v.size(), x))); hx = q.x; hy = q.y; }
    if (k.h != shown) { shown = k.h; headX = hx; headY = hy; repaint(); return; } if (std::abs (hx - headX) < 0.4f && std::abs (hy - headY) < 0.4f) return; for (float x : { headX, hx }) if (x >= 0) repaint (column (x)); headX = hx; headY = hy;
}

void ShaperCurve::still (Graphics& g) const
{
    static const char* labels[4][4] { { "1", "1+", "2", "2+" }, { "1", "2", "3", "4" }, { "1.1", "1.3", "2.1", "2.3" }, { "Bar 1", "2", "3", "4" } }; const int len = ts.length (w); const auto p = plot(); const auto c = colour(); const bool time = w == TimeShaper::time; paintGrid (g, getLocalBounds(), curve().grid > 0 ? curve().grid : 16, StringArray (labels[len], 4));
    for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) { g.setColour (col::text.withAlpha (v == 0.0f ? 0.28f : 0.075f)); g.fillRect (p.getX(), pos (0, v).y - 0.5f, p.getWidth(), 1.0f); }
    if (large) { g.setColour (col::dim.withAlpha (0.8f)); g.setFont (monoFont (9.0f)); for (float v : { 0.0f, 0.5f, 1.0f }) { const double b = TimeShaper::beats (len) * v; const String t = ! time ? percentText (roundToInt (v * 100)) : v == 0.0f ? String ("live") : "-" + (b < 1 ? String (b, 1) : String (roundToInt (b))) + (b > 1 ? " beats" : " beat"); g.drawText (t, Rectangle<float> (p.getRight() + 7, pos (0, v).y - 5, gutter, 10), Justification::centredLeft, false); } }
    const auto l = line(); Path fill (l); const float base = pos (0, 0).y; fill.lineTo (p.getRight(), base); fill.lineTo (p.getX(), base); fill.closeSubPath(); g.setGradientFill (ColourGradient (c.withAlpha (time ? 0.05f : 0.30f), 0, p.getY(), c.withAlpha (time ? 0.30f : 0.05f), 0, p.getBottom(), false)); g.fillPath (fill); paintLine (g, l, c); if (handles()) paintHandles (g, c);
    if (! large) { const auto text = String (time ? "TIME  " : "VOL  ") + (ts.custom (w) ? String ("Custom") : String (ts.pattern (w).name)); g.setFont (monoFont (8.5f)); const float tw = GlyphArrangement::getStringWidth (monoFont (8.5f), text); const auto box = Rectangle<float> (p.getX() + 2, time ? p.getBottom() - 12 : p.getY() + 1, jmin (tw + 6, p.getWidth() - 24), 11); g.setColour (col::line.withAlpha (0.75f)); g.fillRoundedRectangle (box, 2); g.setColour (c.interpolatedWith (col::text, 0.5f)); g.drawText (text, box.reduced (3, 0), Justification::centredLeft, true); }
}
void ShaperCurve::paint (Graphics& g)
{
    const auto c = colour(); Key k; k << (int) (shown & 0xffffffffu) << (int) (shown >> 32) << c << col::line << col::text << col::dim << (int) hover.part << hover.i << (int) held.part << held.i << (over ? 1 : 0);
    im.draw (g, getLocalBounds(), k, [this] (Graphics& q) { still (q); }); if (headX >= 0) paintHead (g, c, headX, headY);
}

void ShaperCurve::pick (int i)
{
    auto& custom = *ts.params[w == TimeShaper::time ? TimeShaper::tcus : TimeShaper::vcus]; if (custom.base >= 0.5f) { if (custom.onUserToggle) custom.onUserToggle(); custom.setBase (0); } auto& p = *ts.params[w == TimeShaper::time ? TimeShaper::tpat : TimeShaper::vpat]; p.setByUser (p.def.toNorm ((float) i)); hover = held = {}; ui.rack.commit(); refresh(); repaint();
}
PopupMenu ShaperCurve::patternMenu()
{
    const Component::SafePointer<ShaperCurve> s (this); auto& p = *ts.params[w == TimeShaper::time ? TimeShaper::tpat : TimeShaper::vpat]; return choiceMenu (p.def, ts.custom (w) ? -1 : (int) p.def.toValue (p.base), [s] (int i) { if (s) s->pick (i); });
}
PopupMenu ShaperCurve::buildMenu (Point<float> at)
{
    auto m = patternMenu(); const Component::SafePointer<ShaperCurve> s (this); m.addSeparator();
    if (const auto h = hitAt (at); h.part == point && h.i > 0 && h.i + 1 < (int) shape().size()) m.addItem ("Delete point", [s, i = h.i] { if (s) s->erase (i); });
    m.addItem ("Draw (Custom)", true, ts.custom (w), [s] { if (s) { s->ts.makeCustom (s->w); s->ui.rack.commit(); s->refresh(); } }); m.addItem ("Clear to a flat line", [s] { if (s) { s->ts.makeCustom (s->w); s->apply (TimeShaper::flat (s->w)); s->ui.rack.commit(); } }); m.addSubMenu ("Grid Snap", gridMenu()); if (! large) m.addItem ("Open large editor", [s] { if (s && s->ui.expand) s->ui.expand (&s->ts); }); return m;
}

//============================================================================== card
TimeShaperView::TimeShaperView (Ui& u, TimeShaper& t) : time (u, t, TimeShaper::time, false), volume (u, t, TimeShaper::volume, false) { addAndMakeVisible (time); addAndMakeVisible (volume); addAndMakeVisible (expand); expand.onClick = [&u, &t] { if (u.expand) u.expand (&t); }; }
void TimeShaperView::resized() { auto r = getLocalBounds(); volume.setBounds (r.removeFromBottom (r.getHeight() * 45 / 100)); r.removeFromBottom (3); time.setBounds (r); expand.setBounds (getWidth() - 20, 2, 18, 18); }

//============================================================================== large editor
TimeShaperEditor::TimeShaperEditor (Ui& u, Module::Ptr m) : ModuleEditor (u, m), time (u, static_cast<TimeShaper&> (*m), TimeShaper::time, true), volume (u, static_cast<TimeShaper&> (*m), TimeShaper::volume, true), ts (static_cast<TimeShaper&> (*m))
{
    addAndMakeVisible (time); addAndMakeVisible (volume); for (int i = 0; i < 6; ++i) { auto* c = controls.add (new ParamControl (ui, &ts, ts.params[i])); c->accent = col::category (i < 3 ? "Time" : "Dynamics"); addAndMakeVisible (c); }
    for (int i = 0; i < 2; ++i) { auto* v = i == 0 ? &time : &volume; addAndMakeVisible (snap[i]); addAndMakeVisible (clear[i]); snap[i].setTooltip ("Grid Snap for this curve (hold Shift to place freely)"); snap[i].onClick = [this, i, v] { v->gridMenu().showMenuAsync (PopupMenu::Options().withTargetComponent (snap[i])); }; clear[i].setButtonText ("Clear"); clear[i].setTooltip ("Back to a flat line: no effect"); clear[i].onClick = [v] { v->pick (0); }; }
}
void TimeShaperEditor::update() { time.refresh(); volume.refresh(); for (int i = 0; i < 2; ++i) snap[i].setButtonText ("Snap " + MsegEditor::gridName (ts.curve[i].grid)); }
String TimeShaperEditor::info() const { auto name = [this] (int w) { return ts.custom (w) ? String ("Custom") : String (ts.pattern (w).name); }; return "Time: " + name (0) + "   Volume: " + name (1); }
void TimeShaperEditor::layout (Rectangle<int>, Rectangle<int> r)
{
    const int h = (r.getHeight() - 6) / 2; for (int i = 0; i < 2; ++i)
    {
        auto row = r.removeFromTop (h); r.removeFromTop (6); auto side = row.removeFromLeft (228).withTrimmedRight (8); (i == 0 ? time : volume).setBounds (row); side = side.withSizeKeepingCentre (side.getWidth(), jmin (side.getHeight(), 92)); auto b = side.removeFromBottom (24).withSizeKeepingCentre (168, 22); snap[i].setBounds (b.removeFromLeft (98)); clear[i].setBounds (b.withTrimmedLeft (6));
        const int w = 60, ch = jmin (64, side.getHeight()); auto k = side.withTrimmedBottom (side.getHeight() - ch); controls[i * 3]->setBounds (k.removeFromLeft (side.getWidth() - 2 * w)); controls[i * 3 + 1]->setBounds (k.removeFromLeft (w)); controls[i * 3 + 2]->setBounds (k);
    }
}
