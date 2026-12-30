#include "EnvelopeView.h"
#include <numeric>

using namespace juce;

String EnvelopeView::timeText (double s)
{
    const double ms = s * 1000.0;
    if (ms >= 999.5) return String (s, std::abs (s - std::round (s)) < 0.005 ? 0 : 2) + "s";
    return fixedText (ms, ms < 9.95 && std::abs (ms - std::round (ms)) > 0.05 ? 1 : 0) + "ms";
}

String EnvelopeView::barText (double beats)
{
    // Every note value (triplets included) is a multiple of 1/192 of a bar
    const int n = roundToInt (beats / 4.0 * 192.0); if (n <= 0) return "0";
    const int whole = n / 192, rest = n % 192, g = std::gcd (rest, 192); const String frac = String (rest / g) + "/" + String (192 / g);
    return whole == 0 ? frac : rest == 0 ? String (whole) + " Bar" : String (whole) + "+" + frac + " Bar";
}

EnvelopeShape EnvelopeView::shape() const
{
    // Draws the audible value of a modulated knob, the set value otherwise
    return env.shapeFrom ([this] (int i)
    {
        auto* p = env.params.getObjectPointerUnchecked (i);
        for (auto* c : ui.rack.getConnections()) if (c->target == env.id && c->param == p->def.id) return p->live.load();
        return p->base.load();
    }, (double) env.bpmUi.load());
}

std::vector<EnvelopeView::Tick> EnvelopeView::labelCandidates (const EnvelopeShape& e)
{
    std::vector<Tick> v { { 0.0, "0" } }; const double axis = e.axis() * 1.0001;
    if (e.sync)
    {
        const double beat = 60.0 / e.bpm;
        for (double b = 64; b >= 0.0624; b *= 0.5) if (b * beat <= axis) v.push_back ({ b * beat, barText (b) });
        for (int bar = 3; bar <= 32; ++bar) if (! isPowerOfTwo (bar) && bar * 4 * beat <= axis) v.push_back ({ bar * 4 * beat, barText (bar * 4) });
    }
    else for (double ms : { 40000.0, 30000.0, 20000.0, 10000.0, 5000.0, 2000.0, 1000.0, 500.0, 250.0, 100.0, 50.0, 25.0, 10.0, 5.0, 2.0, 1.0, 0.5 }) if (ms * 0.001 <= axis) v.push_back ({ ms * 0.001, timeText (ms * 0.001) });
    return v;
}

String EnvelopeView::describe (const EnvelopeShape& e, double s, bool withMs) const
{
    if (! e.sync) return timeText (s);
    const String bar = barText (e.beats (s)); return withMs ? bar + tr (" · ") + timeText (s) : bar;
}

Key EnvelopeView::staticKey() const
{
    Key k; k << env.bpmUi.load() << col::source (ui.rack, env.id); for (auto* p : env.params) { float v = p->base.load(); for (auto* c : ui.rack.getConnections()) if (c->target == env.id && c->param == p->def.id) v = p->live.load(); k << v; } return k;
}
float EnvelopeView::headAt (const EnvelopeShape& e) const { const float pos = env.posUi.load(); return pos < 0 || ! env.connected ? -100.0f : plot().getX() + (float) jlimit (0.0, 1.0, pos / e.axis()) * plot().getWidth(); }

void EnvelopeView::refresh()
{
    const int h = env.hits.load(); const float f0 = flash; if (h != lastHits) { lastHits = h; flash = 1; } else flash = flash < 0.06f ? 0 : flash * 0.75f;
    // Repaints everything if the curve changed, two narrow strips if only the position moved
    const auto k = staticKey().h; const bool over = isMouseOver(); if (k != shownKey || over || wasOver || flash > 0 || f0 > 0) { shownKey = k; wasOver = over; repaint(); }
    const float x = headAt (shape()); if (std::abs (x - headX) > 0.25f) { for (float q : { headX, x }) if (q >= 0) repaint (Rectangle<float> (q - 13, 0, 26, (float) getHeight()).getSmallestIntegerContainer()); headX = x; }
}

void EnvelopeView::paint (Graphics& g)
{
    const auto e = shape(); const auto p = plot(); const auto c = col::source (ui.rack, env.id); const bool hover = isMouseOver(); auto key = staticKey(); key << (hover ? 1 : 0); plotImage.draw (g, getLocalBounds(), key, [&] (Graphics& q) { paintCurve (q, e); if (! hover) paintMarks (q, e, false); });
    if (flash > 0) { g.setGradientFill (ColourGradient (c.withAlpha (0.22f * flash), 0, p.getY(), c.withAlpha (0.0f), 0, p.getBottom(), false)); g.fillPath (area); } if (hover) paintMarks (g, e, true);
    if (const float x = headAt (e); x >= 0)
    {
        const float y = p.getBottom() - jlimit (0.0f, 1.0f, env.phaseUi.load()) * p.getHeight(); g.setColour (c.withAlpha (0.35f)); g.fillRect (x - 0.5f, p.getY(), 1.0f, p.getHeight());
        g.setColour (c.brighter (0.5f).withAlpha (0.18f)); g.fillEllipse (x - 10, y - 10, 20, 20); g.setColour (c.brighter (0.5f).withAlpha (0.3f)); g.fillEllipse (x - 6.5f, y - 6.5f, 13, 13); g.setColour (col::text); g.fillEllipse (x - 3, y - 3, 6, 6);
    }
}

void EnvelopeView::paintCurve (Graphics& g, const EnvelopeShape& e)
{
    const auto full = getLocalBounds().toFloat(), p = plot(); const auto c = col::source (ui.rack, env.id); const double axis = e.axis();
    auto X = [&] (double t) { return p.getX() + (float) (jlimit (0.0, 1.0, t / axis)) * p.getWidth(); }; auto Y = [&] (float v) { return p.getBottom() - v * p.getHeight(); };
    g.setColour (col::line); g.fillRoundedRectangle (full, 4);
    // Fine, evenly spaced grid
    double step = e.sync ? 0.0625 * 60.0 / e.bpm : 0.0005; for (int k = 0; step / axis * p.getWidth() < 12.0 && k < 60; ++k) step *= e.sync ? 2.0 : (k % 3 == 1 ? 2.5 : 2.0);
    g.setColour (col::track.withAlpha (0.35f)); for (double t = 0; t <= axis * 1.0001; t += step) g.fillRect (X (t), p.getY(), 1.0f, p.getHeight());

    // Labels: large values first, small ones that do not fit are skipped
    const auto font = monoFont (10.0f); g.setFont (font); std::vector<Range<float>> used;
    for (auto& t : labelCandidates (e))
    {
        const float w = GlyphArrangement::getStringWidth (font, t.text) + 2, x = X (t.at), l = jlimit (full.getX() + 3, full.getRight() - 3 - w, x - w * 0.5f); const Range<float> r (l - 4, l + w + 4);
        if (std::any_of (used.begin(), used.end(), [&] (auto& u) { return u.intersects (r); })) continue; used.push_back (r);
        g.setColour (col::track.brighter (0.15f)); g.fillRect (x, p.getY(), 1.0f, p.getHeight() + 3); g.setColour (col::text.withAlpha (0.82f)); g.drawText (t.text, Rectangle<float> (l, p.getBottom() + 2, w, 12), Justification::centred, false);
    }

    // Curve: one sample per pixel plus the corner points (so a short attack peak is not lost)
    std::vector<double> ts { 0.0, e.a, e.a + e.h, e.ahd(), e.releaseAt() }; const int N = jmax (2, (int) p.getWidth()); for (int i = 0; i <= N; ++i) ts.push_back (axis * i / N); std::sort (ts.begin(), ts.end());
    Path line; line.startNewSubPath (p.getX(), Y (0)); for (double t : ts) if (t <= axis) line.lineTo (X (t), Y (e.level (t)));
    area = line; area.lineTo (p.getRight(), Y (0)); area.closeSubPath();
    g.setGradientFill (ColourGradient (c.withAlpha (0.28f), 0, p.getY(), c.withAlpha (0.03f), 0, p.getBottom(), false)); g.fillPath (area); g.setColour (c); g.strokePath (line, PathStrokeType (1.8f, PathStrokeType::curved));
}

void EnvelopeView::paintMarks (Graphics& g, const EnvelopeShape& e, bool hovering)
{
    const auto full = getLocalBounds().toFloat(), p = plot(); const auto c = col::source (ui.rack, env.id); const double axis = e.axis(); auto X = [&] (double t) { return p.getX() + (float) (jlimit (0.0, 1.0, t / axis)) * p.getWidth(); }; auto Y = [&] (float v) { return p.getBottom() - v * p.getHeight(); };

    // Breakpoints; those on the same spot merge into one (e.g. AH)
    struct Point_ { double t; float v; String name; }; std::vector<Point_> pts;
    auto addPoint = [&] (double t, float v, const char* n) { if (t > axis * 1.0001) return; if (! pts.empty() && X (t) - X (pts.back().t) < 3) { pts.back().name << n; pts.back().t = t; pts.back().v = v; } else pts.push_back ({ t, v, n }); };
    addPoint (e.a, 1, "A"); addPoint (e.a + e.h, 1, "H"); addPoint (e.ahd(), e.s, "D"); if (e.usesRelease) addPoint (e.releaseAt() + e.r, 0, "R");
    const auto m = getMouseXYRelative().toFloat(); const bool hover = hovering && full.contains (m); int near = -1; float best = 12; if (hover) for (int i = 0; i < (int) pts.size(); ++i) { const float d = m.getDistanceFrom ({ X (pts[(size_t) i].t), Y (pts[(size_t) i].v) }); if (d < best) { best = d; near = i; } }
    for (int i = 0; i < (int) pts.size(); ++i)
    {
        auto& q = pts[(size_t) i]; const float x = X (q.t), y = Y (q.v), r = i == near ? 4.5f : 3.0f; g.setColour (col::line); g.fillEllipse (x - r - 1, y - r - 1, 2 * r + 2, 2 * r + 2); g.setColour (i == near ? col::text : c.brighter (0.4f)); g.fillEllipse (x - r, y - r, 2 * r, 2 * r);
    }

    // Top row: end times of the stages or the cursor position on the left, the total on the right
    auto top = full.withHeight (16).reduced (8, 0); const auto small = monoFont (10.5f); g.setFont (small);
    String total = "Total: " + (e.sync ? barText (e.beats (e.total())) + (e.beats (e.total()) < 3.999 && e.total() > 0 ? " Bar" : "") + tr (" · ") : String()) + timeText (e.total());
    if (e.period > 0) total << "  / " << SyncDiv::names()[roundToInt (env.params[Envelope::every]->def.toValue (env.params[Envelope::every]->base.load()))];
    const float tw = GlyphArrangement::getStringWidth (small, total) + 4; g.setColour (e.truncated() ? col::warn : col::text); g.drawText (total, top.removeFromRight (tw), Justification::centredRight, false); top.removeFromRight (10);

    String left; Colour lc = col::dim;
    if (near >= 0) { auto& q = pts[(size_t) near]; left = q.name + " ends " + describe (e, q.t, true); lc = c.brighter (0.4f); }
    else if (hover) { const double t = jlimit (0.0, 1.0, (double) ((m.x - p.getX()) / p.getWidth())) * axis; g.setColour (col::text.withAlpha (0.35f)); g.fillRect (X (t), p.getY(), 1.0f, p.getHeight()); left = timeText (t); if (e.sync) left = String (e.beats (t) / 4.0, 3) + " Bar" + tr (" · ") + left; left << "   " << percentText (roundToInt (e.level (t) * 100)); lc = col::text; }
    else for (auto& q : pts) left << (left.isEmpty() ? "" : "  ") << q.name << " " << describe (e, q.t, false);
    g.setColour (lc); g.drawText (left, top, Justification::centredLeft, true);
}
