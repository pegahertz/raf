#include "LiveViews.h"

using namespace juce;

bool onScreen (const Component& c)
{
    if (! c.isShowing()) return false;
    if (auto* v = c.findParentComponentOfClass<Viewport>()) return v->getLocalBounds().intersects (v->getLocalArea (&c, c.getLocalBounds()));
    return true;
}
static float dbOf (float peak) { return Decibels::gainToDecibels (peak, -100.0f); }

//============================================================================== RollImage
void RollImage::Pixel::over (Colour c, float alpha)
{
    const float k = jlimit (0.0f, 1.0f, alpha), left = 1 - k;
    r = r * left + c.getFloatRed() * k; g = g * left + c.getFloatGreen() * k; b = b * left + c.getFloatBlue() * k; a = a * left + k;
}
int RollImage::Pixel::argb() const { auto q = [] (float x) { return (int) (x * 255 + 0.5f); }; return (q (a) << 24) | (q (r) << 16) | (q (g) << 8) | q (b); }

bool RollImage::pull (const LiveTap& tap, Rectangle<float> area, float s, const Painter& paint)
{
    constexpr int group = 2;                                  // two columns of the ring make one logical pixel: 60 pixels per second
    const int w = (int) std::ceil (area.getWidth() * s), h = (int) std::ceil (area.getHeight() * s); if (w < 8 || h < 8) return false;
    const auto head = tap.written();
    if (pixels.empty() || w != W || h != H) { W = w; H = h; scale = s; pixels.assign ((size_t) (W * H), 0); column.resize ((size_t) H); seen = head; still = W; carry = recent = 0; last = {}; std::fill (std::begin (held), std::end (held), 0.0f); dirty = true; return true; }

    int fresh = (int) (head - seen) / group; if (fresh <= 0) return false;
    if (fresh > LiveTap::kSize / group - 8) { seen = head - (juce::uint32) (LiveTap::kSize / 2); fresh = LiveTap::kSize / 2 / group; }
    if (const int most = (int) ((float) W / s); fresh > most) { seen += (juce::uint32) ((fresh - most) * group); fresh = most; }

    // In silence there is nothing left to scroll once the screen has emptied
    std::vector<Cell> cells ((size_t) fresh); bool empty = true;
    for (auto& c : cells)
    {
        for (int k = 0; k < group; ++k, ++seen) { const auto& x = tap.at (seen); c.in = jmax (c.in, x.in.load (std::memory_order_relaxed)); c.out = jmax (c.out, x.out.load (std::memory_order_relaxed)); c.cut = jmax (c.cut, x.cut.load (std::memory_order_relaxed)); }
        held[heldAt++ % 12] = c.cut; empty &= c.in < 1.0e-4f && c.out < 1.0e-4f && c.cut < 0.05f;
    }
    recent = *std::max_element (std::begin (held), std::end (held));
    const float exact = (float) fresh * s + carry; const int shift = jmin (W, (int) exact); carry = exact - (float) shift;
    if (empty && still >= W) return false;
    still = empty ? still + shift : 0;

    for (int y = 0; y < H; ++y) { auto* row = pixels.data() + y * W; std::memmove (row, row + shift, (size_t) (W - shift) * sizeof (int)); }
    int x = W - shift;
    for (int i = 0; i < fresh; ++i)
    {
        const int to = i == fresh - 1 ? W : W - shift + (int) ((float) (i + 1) * (float) shift / (float) fresh); if (to <= x) continue;
        std::fill (column.begin(), column.end(), Pixel()); paint (cells[(size_t) i], last, (float) H, column); last = cells[(size_t) i];
        for (int y = 0; y < H; ++y) { const int p = column[(size_t) y].argb(); for (int k = x; k < to; ++k) pixels[(size_t) (y * W + k)] = p; } x = to;
    }
    return dirty = true;
}
void RollImage::draw (Graphics& g, Rectangle<float> area)
{
    if (pixels.empty()) return; if (! image.isValid() || image.getWidth() != W || image.getHeight() != H) { image = Image (Image::ARGB, W, H, true); dirty = true; }
    if (dirty) { dirty = false; Image::BitmapData bits (image, Image::BitmapData::writeOnly); for (int y = 0; y < H; ++y) std::memcpy (bits.getLinePointer (y), pixels.data() + y * W, (size_t) W * sizeof (int)); }
    g.setOpacity (1.0f); g.drawImageTransformed (image, AffineTransform::scale (1.0f / scale).translated (area.getPosition()));
}

//============================================================================== RollGraph
RollGraph::RollGraph (Ui& u, Spec s) : ui (u), spec (std::move (s))
{
    if (spec.line != nullptr) setTooltip (spec.clip ? "Drag the line to set the ceiling (Shift: fine). Bright peaks are what the limiter takes off" : "Drag the line to set the threshold (Shift: fine). The curve from the top is the gain reduction"); else setTooltip ("Output protection: bright peaks are what it takes off");
}
float RollGraph::lineDb() const { if (spec.line != nullptr) return spec.line->def.toValue (spec.line->base); return spec.ceiling ? spec.ceiling() : 0.0f; }
// With a low ceiling the wave is enlarged by powers of two; the ceiling line always stays in the upper half
float RollGraph::zoom() const { if (! spec.clip) return 1; if (dragging) return shownZoom; /* the line must not slip away under the hand */ float z = 1; const float c = Decibels::decibelsToGain (lineDb()); while (z < 32 && c * z < 0.5f) z *= 2; return z; }
float RollGraph::dbAt (float y) const { const auto p = plot(); if (spec.clip) return Decibels::gainToDecibels (jmax (0.0f, p.getCentreY() - y) / (0.5f * p.getHeight()) * 1.5f / shownZoom, -60.0f); return topDb - (topDb - floorDb) * (y - p.getY()) / p.getHeight(); }
float RollGraph::lineY() const
{
    const auto p = plot(); if (spec.clip) return p.getCentreY() - 0.5f * p.getHeight() * jmin (1.0f, Decibels::decibelsToGain (lineDb()) * zoom() / 1.5f);
    return p.getY() + p.getHeight() * (topDb - lineDb()) / (topDb - floorDb);
}
void RollGraph::paintLevels (const RollImage::Cell& c, const RollImage::Cell& was, float H, std::vector<RollImage::Pixel>& col) const
{
    auto level = [H] (float peak) { return H * jlimit (0.0f, 1.0f, (topDb - dbOf (peak)) / (topDb - floorDb)); }; auto down = [H] (float cut) { return H * jlimit (0.0f, 1.0f, cut / cutRange); };
    const float in = level (c.in), out = level (c.out), g0 = down (was.cut), g1 = down (c.cut), thick = 0.8f * scale, top = jmin (g0, g1) - thick, bottom = jmax (g0, g1) + thick; const bool any = c.cut > 0.05f || was.cut > 0.05f;
    for (int y = 0; y < (int) H; ++y)
    {
        auto& p = col[(size_t) y]; const float at = (float) y + 1; auto below = [at] (float edge) { return jlimit (0.0f, 1.0f, at - edge); };
        p.over (col::text, 0.17f * below (in)); const float body = below (out); p.over (spec.colour, 0.34f * body); p.over (spec.colour.brighter (0.4f), 0.85f * jmin (body, jlimit (0.0f, 1.0f, out + 1.2f * scale - at + 1)));
        if (any) { p.over (col::warn, 0.07f * (1 - below (g1))); p.over (col::warn, 0.95f * jmin (jlimit (0.0f, 1.0f, at - top), jlimit (0.0f, 1.0f, bottom - at + 1))); }
    }
}
void RollGraph::paintClip (const RollImage::Cell& c, float H, std::vector<RollImage::Pixel>& col) const
{
    const float mid = 0.5f * H, k = mid * shownZoom / 1.5f, body = jmin (mid, c.out * k), peak = jmin (mid, c.in * k), edge = mid * jmin (1.0f, Decibels::decibelsToGain (lineDb()) * shownZoom / 1.5f); const bool cut = c.cut > 0.05f && c.in > c.out;
    for (int y = 0; y < (int) H; ++y)
    {
        const float d = std::abs ((float) y + 0.5f - mid); auto inside = [d] (float r) { return jlimit (0.0f, 1.0f, r - d + 0.5f); }; auto& p = col[(size_t) y];
        if (cut) p.over (col::warn, 0.9f * inside (jmax (peak, edge + 1)) * (1 - inside (jmin (body, edge)))); p.over (spec.colour, (0.5f + 0.25f * d / mid) * inside (body));
    }
}
void RollGraph::step()
{
    if (! onScreen (*this)) return; spec.tap->want (ui.rack.rate()); const float z = zoom(), line = lineDb(); if (! exactlyEqual (z, shownZoom)) { shownZoom = z; roll.clear(); }
    const bool moved = roll.pull (*spec.tap, plot(), scale, [this] (auto& c, auto& was, float h, auto& column) { if (spec.clip) paintClip (c, h, column); else paintLevels (c, was, h, column); });
    if (++beat >= 3) { beat = 0; const int now = roundToInt (roll.cut() * 10); if (now != shownCut) { shownCut = now; repaint(); return; } }      // the number changes at most 10 times a second
    if (! exactlyEqual (line, shownLine)) { shownLine = line; repaint(); } else if (moved) repaint();
}
void RollGraph::paint (Graphics& g)
{
    scale = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); const auto p = plot(); const auto all = getLocalBounds();
    back.draw (g, all, Key() << 1 << col::line << col::text << col::dim << shownZoom << (int) spec.clip, [&] (Graphics& q)
    {
        q.setColour (col::line); q.fillRoundedRectangle (all.toFloat(), 4);         if (spec.clip) { q.setColour (col::text.withAlpha (0.14f)); q.fillRect (p.getX(), p.getCentreY() - 0.5f, p.getWidth(), 1.0f); return; }
        for (int d = 0; d >= -48; d -= 12) { const float y = p.getY() + p.getHeight() * (topDb - (float) d) / (topDb - floorDb); q.setColour (col::text.withAlpha (d == 0 ? 0.16f : 0.07f)); q.fillRect (p.getX(), y - 0.5f, p.getWidth(), 1.0f); }
    });
    { Graphics::ScopedSaveState ss (g); g.reduceClipRegion (p.toNearestInt()); roll.draw (g, p); }
    // The scale labels sit above the scrolling graph on their own background, readable over any colour
    if (! spec.clip) marks.draw (g, all.withWidth (30), Key() << 2 << col::line << col::text, [&] (Graphics& q)
    {
        q.setFont (monoFont (9.0f)); for (int d : { 0, -24 }) { const Rectangle<float> tag (p.getX() + 2, jmax (p.getY() + 1, p.getY() + p.getHeight() * (topDb - (float) d) / (topDb - floorDb) - 5.5f), d == 0 ? 11.0f : 23.0f, 11); q.setColour (col::line.withAlpha (0.9f)); q.fillRoundedRectangle (tag, 2.5f); q.setColour (col::text); q.drawText (String (d), tag, Justification::centred, false); }
    });

    const float y = lineY(); const auto c = dragging || hot ? col::text : col::text.withAlpha (0.75f); g.setColour (c); g.fillRect (p.getX(), y - 0.5f, p.getWidth(), 1.0f); if (spec.clip) { g.setColour (c.withMultipliedAlpha (0.55f)); g.fillRect (p.getX(), 2 * p.getCentreY() - y - 0.5f, p.getWidth(), 1.0f); }
    if (spec.line != nullptr) { Path t; t.addTriangle (p.getRight(), y - 4, p.getRight(), y + 4, p.getRight() - 6, y); g.setColour (c); g.fillPath (t); }
    g.setFont (monoFont (9.5f)); if (hot || dragging || spec.line == nullptr) { const auto text = spec.line != nullptr ? spec.line->def.text (spec.line->base) : spec.title; const float ty = y + 11 > p.getBottom() ? y - 12 : y + 2; g.setColour (col::text.withAlpha (0.9f)); g.drawText (text, Rectangle<float> (p.getRight() - 96, ty, 88, 10), Justification::centredRight, false); }
    if (shownCut > 0) { const Rectangle<float> tag (p.getX() + 3, p.getBottom() - 16, 58, 14); g.setColour (col::line.withAlpha (0.82f)); g.fillRoundedRectangle (tag, 3); g.setColour (col::warn); g.setFont (monoFont (11)); g.drawText ("-" + String ((float) shownCut * 0.1f, 1) + " dB", tag, Justification::centred, false); }
}
void RollGraph::mouseMove (const MouseEvent& e) { const bool h = spec.line != nullptr && std::abs (e.position.y - lineY()) < 8; if (h != hot) { hot = h; setMouseCursor (h ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor); repaint(); } }
void RollGraph::mouseExit (const MouseEvent&) { if (hot && ! dragging) { hot = false; repaint(); } }
void RollGraph::mouseDown (const MouseEvent& e) { mouseMove (e); if (! hot || e.mods.isPopupMenu()) return; shownZoom = zoom(); dragging = true; gripY = lineY(); lastY = e.position.y; spec.line->gesture (true); }
void RollGraph::mouseDrag (const MouseEvent& e)
{
    if (! dragging) return; gripY += (e.position.y - lastY) * (e.mods.isShiftDown() ? 0.2f : 1.0f); lastY = e.position.y;
    spec.line->setValue (jlimit (spec.line->def.min, spec.line->def.max, dbAt (gripY))); repaint();
}
void RollGraph::mouseUp (const MouseEvent&) { if (! dragging) return; dragging = hot = false; spec.line->gesture (false); ui.rack.commit(); repaint(); }

DynView::DynView (Ui& u, Module& m) : keep (&m), graph (u, { m.live(), m.type == "limit", m.find (m.type == "limit" ? "ceil" : "thr"), {}, col::category (getModuleCategory (m.type)), {} }) { addAndMakeVisible (graph); }

//============================================================================== ScopeView
ScopeView::ScopeView (Ui& u) : ui (u)
{
    static const char* const names[] { "Pitch", "1/4", "1/2", "1 Bar" }; static const char* const tips[] { "Pitch Lock: three cycles of the note, held still", "Tempo Sync: one beat", "Tempo Sync: two beats", "Tempo Sync: one bar" };
    for (int i = 0; i < 4; ++i) { auto& m = modes[i]; m.setButtonText (names[i]); m.setTooltip (tips[i]); m.setConnectedEdges ((i > 0 ? Button::ConnectedOnLeft : 0) | (i < 3 ? Button::ConnectedOnRight : 0)); m.onClick = [this, i] { setMode (i); if (ui.rack.onEdited) ui.rack.onEdited(); }; addAndMakeVisible (m); } setMode (ui.proc.scopeMode);
}
void ScopeView::setMode (int m) { ui.proc.scopeMode = jlimit (0, 3, m); for (int i = 0; i < 4; ++i) modes[i].setToggleState (i == ui.proc.scopeMode, dontSendNotification); W = 0; head = -1; repaint(); }
void ScopeView::resized() { auto r = getLocalBounds().removeFromTop (18).withTrimmedLeft (1); static const int w[] { 46, 34, 34, 46 }; for (int i = 0; i < 4; ++i) modes[i].setBounds (r.removeFromLeft (w[i])); }
void ScopeView::fit()
{
    const auto p = plot(); const int w = (int) std::ceil ((float) p.getWidth() * scale), h = (int) std::ceil ((float) p.getHeight() * scale); if (w == W && h == H) return;
    W = jmax (8, w); H = jmax (8, h); drawn = scale; image = Image (Image::ARGB, W, H, true); low.assign ((size_t) W, 0.0f); high.assign ((size_t) W, 0.0f); head = -1;
}
// A line spanning [top, bottom] in an empty pixel column, edges softened by coverage
void ScopeView::column (Image::BitmapData& bits, int x, float t, float b) const
{
    const float half = 0.75f * scale, from = t - half, to = b + half; const auto c = col::macro; const float r = c.getFloatRed() * 255, g = c.getFloatGreen() * 255, bl = c.getFloatBlue() * 255;
    for (int y = jmax (0, (int) from), end = jmin (H, (int) to + 1); y < end; ++y) { const float a = jlimit (0.0f, 1.0f, jmin ((float) y + 1 - from, to - (float) y)); reinterpret_cast<int*> (bits.getLinePointer (y))[x] = a <= 0 ? 0 : ((int) (a * 255 + 0.5f) << 24) | ((int) (r * a + 0.5f) << 16) | ((int) (g * a + 0.5f) << 8) | (int) (bl * a + 0.5f); }
}
void ScopeView::step()
{
    if (! onScreen (*this)) return; auto& tap = ui.rack.scope; const double sr = ui.rack.rate(); tap.want (sr); if (! exactlyEqual (sr, rate)) { rate = sr; finder.prepare (sr); started = false; }
    const auto now = tap.written(); if (! started) { started = true; seen = now; return; } int n = (int) (now - seen); if (n <= 0) return; const int most = ScopeTap::kSize / 2; if (n > most) { seen = now - (juce::uint32) most; n = most; }
    a.resize ((size_t) n); b.resize ((size_t) n); double l2 = 0, r2 = 0, x = 0; float peak = 0; for (int i = 0; i < n; ++i) { const auto k = (seen + (juce::uint32) i) & (ScopeTap::kSize - 1); const float l = tap.l[k].load (std::memory_order_relaxed), r = tap.r[k].load (std::memory_order_relaxed); a[(size_t) i] = l; b[(size_t) i] = r; l2 += l * l; r2 += r * r; x += l * r; peak = jmax (peak, std::abs (l), std::abs (r)); }

    const double keep = std::exp (-(double) n / (sr * 0.25)); ll = ll * keep + l2; rr = rr * keep + r2; lr = lr * keep + x; const double e = std::sqrt (ll * rr); corr = e > 1.0e-7 ? (float) jlimit (-1.0, 1.0, lr / e) : corr; ++turn; if (std::abs (corr - shownCorr) > 0.008f && turn % 3 == 0) { shownCorr = corr; repaint (meter()); }
    // Quiet sound is enlarged 2 / 4 / 8 times to stay readable
    top = jmax (peak, top * (float) std::exp (-(double) n / (sr * 1.5))); auto zoom = [] (float t) { return t < 0.11f ? 8.0f : t < 0.22f ? 4.0f : t < 0.45f ? 2.0f : 1.0f; };
    const float most1 = zoom (top), calm = zoom (top * 1.3f), next = most1 < gain ? most1 : calm > gain ? calm : gain; if (! exactlyEqual (next, gain)) { gain = next; repaint(); }      // enlarge late, shrink at once: no flicker at the boundary
    fit(); const auto from = seen; seen = now; if (peak < 1.0e-5f) { if (quiet > 12) return; ++quiet; } else quiet = 0;
    if (ui.proc.scopeMode == pitch) { finder.push (a.data(), b.data(), n, 30, 1500); if (turn % 3 == 0) return; /* 20 frames a second are enough for a standing wave */ locked (now); repaint (plot()); } else swept (from, now);
}
// Three periods. The start comes from the phase of the fundamental: the wave stays still whatever harmonics it carries
void ScopeView::locked (juce::uint32 end)
{
    auto& tap = ui.rack.scope; auto at = [&tap] (juce::uint32 i) { const auto k = i & (ScopeTap::kSize - 1); return 0.5f * (tap.l[k].load (std::memory_order_relaxed) + tap.r[k].load (std::memory_order_relaxed)); };
    const bool good = finder.hz > 0 && finder.clarity > 0.75f; if (good) { hz = finder.hz; unread = 0; } else if (++unread > 10) hz = 0;
    const int safe = ScopeTap::kSize - ScopeTap::kSize / 4; double len = 0.03 * rate, start = 0; const bool retell = turn - toldAt >= 6; String text;
    if (hz > 0)
    {
        const double period = rate / hz; const int cycles = 4 * period < safe ? 3 : 2; len = cycles * period; const int L = (int) len, stride = jmax (1, L / 480); double re = 0, im = 0; const double w = MathConstants<double>::twoPi / period; const auto s0 = end - (juce::uint32) L;
        for (int i = 0; i < L; i += stride) { const double v = at (s0 + (juce::uint32) i), p = w * i; re += v * std::cos (p); im += v * std::sin (p); }
        double shift = -std::atan2 (re, im) / w; shift -= std::floor (shift / period) * period; start = -len - period + shift; if (retell) text = PitchTracker::noteName (PitchTracker::noteOf (hz)) + "  " + (hz < 100 ? String (hz, 1) : String (roundToInt (hz))) + " Hz";
    }
    else { const int L = (int) len; start = -2.0 * L; float prev = at (end - (juce::uint32) (2 * L)); for (int i = 1; i < L; ++i) { const float v = at (end - (juce::uint32) (2 * L) + (juce::uint32) i); if (prev <= 0 && v > 0) { start = -2.0 * L + i; break; } prev = v; } }
    if (retell && text != note) { note = text; toldAt = turn; repaint (getLocalBounds().removeFromTop (18)); }      // text at most 5 times a second

    Image::BitmapData bits (image, Image::BitmapData::writeOnly); for (int y = 0; y < H; ++y) std::memset (bits.getLinePointer (y), 0, (size_t) W * 4);
    const float mid = 0.5f * (float) H, k = mid * 0.94f * gain; const double dx = len / W; auto value = [&] (double p) { const double f = std::floor (p); const auto i = end + (juce::uint32) (juce::int64) f; const float u = (float) (p - f); return at (i) * (1 - u) + at (i + 1) * u; };
    float prev = value (start); drift = std::abs (prev);
    for (int x = 0; x < W; ++x)
    {
        const double p0 = start + x * dx, p1 = jmin (-2.0, p0 + dx); const float next = value (p1); float lo = jmin (prev, next), hi = jmax (prev, next); for (juce::int64 i = (juce::int64) std::ceil (p0); i < (juce::int64) p1; ++i) { const float v = at (end + (juce::uint32) i); lo = jmin (lo, v); hi = jmax (hi, v); }
        column (bits, x, jlimit (1.0f, (float) H - 1, mid - hi * k), jlimit (1.0f, (float) H - 1, mid - lo * k)); prev = next;
    }
}
// Beat-locked sweep: only newly arrived columns are written
void ScopeView::swept (juce::uint32 from, juce::uint32 end)
{
    auto& tap = ui.rack.scope; const double beats = ui.proc.scopeMode == quarter ? 1 : ui.proc.scopeMode == half ? 2 : 4, per = tap.perSample.load (std::memory_order_relaxed) / beats, a0 = tap.anchor.load (std::memory_order_relaxed) / beats; const int n = (int) (end - from);
    double pos = a0 + from * per; pos -= std::floor (pos); const int first = head; int least = W, most = -1; const float mid = 0.5f * (float) H, k = mid * 0.94f * gain; Image::BitmapData bits (image, Image::BitmapData::readWrite);
    auto wipe = [&] (int x) { for (int y = 0; y < H; ++y) reinterpret_cast<int*> (bits.getLinePointer (y))[x] = 0; }; auto flush = [&] (int x) { wipe (x); column (bits, x, jlimit (1.0f, (float) H - 1, mid - high[(size_t) x] * k), jlimit (1.0f, (float) H - 1, mid - low[(size_t) x] * k)); least = jmin (least, x); most = jmax (most, x); };
    for (int i = 0; i < n; ++i, pos += per)
    {
        if (pos >= 1) pos -= 1; const int x = jmin (W - 1, (int) (pos * W)); const float lo = jmin (a[(size_t) i], b[(size_t) i]), hi = jmax (a[(size_t) i], b[(size_t) i]);
        if (x != head) { if (head >= 0) { flush (head); if (x > head) for (int y = head + 1; y < x; ++y) { low[(size_t) y] = low[(size_t) head]; high[(size_t) y] = high[(size_t) head]; flush (y); } } const bool on = head >= 0 && x == head + 1; const float jl = on ? high[(size_t) head] : hi, jh = on ? low[(size_t) head] : lo; head = x; low[(size_t) x] = jmin (lo, jl); high[(size_t) x] = jmax (hi, jh); if (jl < lo || jh > hi) { low[(size_t) x] = lo; high[(size_t) x] = hi; } }
        else { low[(size_t) x] = jmin (low[(size_t) x], lo); high[(size_t) x] = jmax (high[(size_t) x], hi); }
    }
    if (head >= 0) flush (head); const int gap = roundToInt (7 * scale); for (int g = 1; g <= gap; ++g) { const int x = head + g; if (x >= W) break; wipe (x); most = jmax (most, x); }
    if (most < least) return; if (head < first) { least = 0; most = W - 1; } const auto p = plot(); repaint (Rectangle<int> (p.getX() + (int) ((float) least / scale) - 1, p.getY(), (int) ((float) (most - least + 1) / scale) + 4, p.getHeight()).getIntersection (p));
}
void ScopeView::paint (Graphics& g)
{
    scale = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); const auto p = plot(), clip = g.getClipBounds(); const bool isPitch = ui.proc.scopeMode == pitch;
    if (clip.intersects (p))
    {
        back.draw (g, p, Key() << 2 << col::line << col::text << (int) isPitch, [&] (Graphics& q) { const auto r = p.withZeroOrigin().toFloat(); q.setColour (col::line); q.fillRoundedRectangle (r, 4); q.setColour (col::text.withAlpha (0.13f)); q.fillRect (r.getX(), r.getCentreY() - 0.5f, r.getWidth(), 1.0f); q.setColour (col::text.withAlpha (0.07f)); const int parts = isPitch ? 3 : 4; for (int i = 1; i < parts; ++i) q.fillRect (r.getWidth() * (float) i / (float) parts, r.getY(), 1.0f, r.getHeight()); });
        if (image.isValid()) { g.setOpacity (1.0f); g.drawImageTransformed (image, AffineTransform::scale (1.0f / drawn).translated (p.getPosition().toFloat())); }
        if (! isPitch && head >= 0) { g.setColour (col::text.withAlpha (0.8f)); g.fillRect ((float) p.getX() + (float) (head + 1) / drawn, (float) p.getY(), 1.0f, (float) p.getHeight()); }
    }
    if (auto t = getLocalBounds().removeFromTop (18).withTrimmedLeft (168); clip.intersects (t)) { g.setFont (monoFont (10)); g.setColour (col::dim); const auto zoom = gain > 1 ? "x" + String (roundToInt (gain)) : String(); g.drawText (isPitch ? (note.isEmpty() ? "no pitch" : note) + (zoom.isEmpty() ? "" : "  " + zoom) : zoom, t, Justification::centredRight, false); }
    if (const auto m = meter(); clip.intersects (m))
    {
        auto r = m.toFloat(); g.setFont (monoFont (9)); g.setColour (col::dim); g.drawText ("-1", r.removeFromLeft (16), Justification::centredLeft, false); const auto value = r.removeFromRight (36); g.drawText ("+1", r.removeFromRight (16), Justification::centredRight, false); r = r.withSizeKeepingCentre (r.getWidth(), 5); g.setColour (col::line); g.fillRoundedRectangle (r, 2);
        const float x = r.getX() + r.getWidth() * 0.5f * (corr + 1), mid = r.getCentreX(); const auto c = corr < 0 ? col::warn : col::led; g.setColour (c.withAlpha (0.55f)); g.fillRect (jmin (x, mid), r.getY() + 1, std::abs (x - mid), r.getHeight() - 2); g.setColour (c); g.fillRoundedRectangle (x - 1.5f, r.getY() - 2, 3, r.getHeight() + 4, 1.5f); g.setColour (col::text.withAlpha (0.4f)); g.fillRect (mid - 0.5f, r.getY() - 1, 1.0f, r.getHeight() + 2);
        g.setColour (col::text); g.drawText ((corr >= 0 ? "+" : "") + String (corr, 2), value, Justification::centredRight, false);
    }
}

//============================================================================== XYPad
XYPad::XYPad (Ui& u) : ui (u)
{
    setTooltip ("Drag to move two macros at once. FL Studio records both"); for (auto* b : { &x, &y }) { addAndMakeVisible (b); b->setColour (TextButton::buttonColourId, col::cardHi); b->setTooltip ("Choose the macro for this axis"); } x.onClick = [this] { choose (false); }; y.onClick = [this] { choose (true); };
}
Param& XYPad::param (bool v) const { return *ui.rack.macros->params[jlimit (0, kNumMacros - 1, v ? ui.proc.padY : ui.proc.padX)]; }
// Both axes cannot use the same Macro: picking it swaps them
void XYPad::assign (bool v, int m) { auto &mine = v ? ui.proc.padY : ui.proc.padX, &other = v ? ui.proc.padX : ui.proc.padY; if (m == other) other = mine; mine = m; shownX = -1; if (ui.rack.onEdited) ui.rack.onEdited(); }
void XYPad::choose (bool v) { PopupMenu m; m.addSectionHeader (v ? "Y axis" : "X axis"); for (int i = 0; i < kNumMacros; ++i) m.addItem (ui.rack.macroNames[i], true, i == (v ? ui.proc.padY : ui.proc.padX), [s = Component::SafePointer<XYPad> (this), v, i] { if (s) s->assign (v, i); }); m.showMenuAsync (PopupMenu::Options().withTargetComponent (v ? y : x)); }
void XYPad::resized() { auto r = getLocalBounds().reduced (6, 0); y.setBounds (r.removeFromTop (18).removeFromLeft (r.getWidth() * 2 / 3)); x.setBounds (r.removeFromBottom (18).withTrimmedTop (1).removeFromRight (r.getWidth() * 2 / 3)); }
void XYPad::step()
{
    if (! onScreen (*this)) return; const float a = param (false).base, b = param (true).base; const auto names = ui.rack.macroNames[ui.proc.padX] + "\n" + ui.rack.macroNames[ui.proc.padY]; if (exactlyEqual (a, shownX) && exactlyEqual (b, shownY) && names == told) return;
    shownX = a; shownY = b; told = names; x.setButtonText ("X  " + ui.rack.macroNames[ui.proc.padX] + "  " + percentText (roundToInt (a * 100))); y.setButtonText ("Y  " + ui.rack.macroNames[ui.proc.padY] + "  " + percentText (roundToInt (b * 100))); repaint (field().expanded (6).toNearestInt());
}
void XYPad::move (Point<float> p) { const auto f = field(); param (false).setBase ((p.x - f.getX()) / f.getWidth()); param (true).setBase ((f.getBottom() - p.y) / f.getHeight()); step(); }
void XYPad::mouseDown (const MouseEvent& e) { if (e.mods.isPopupMenu() || ! field().expanded (4).contains (e.position)) return; dragging = true; param (false).gesture (true); param (true).gesture (true); move (e.position); }
void XYPad::mouseDrag (const MouseEvent& e) { if (dragging) move (e.position); }
void XYPad::release() { if (! dragging) return; dragging = false; param (false).gesture (false); param (true).gesture (false); ui.rack.commit(); }
void XYPad::mouseUp (const MouseEvent&) { release(); repaint(); }
void XYPad::paint (Graphics& g)
{
    const auto f = field(); const auto box = f.expanded (4, 2).toNearestInt(); back.draw (g, box, Key() << 3 << col::line << col::text, [&] (Graphics& q) { const auto r = box.withZeroOrigin().toFloat(), i = r.reduced (4, 2); q.setColour (col::line); q.fillRoundedRectangle (r, 4); q.setColour (col::text.withAlpha (0.06f)); for (int k = 1; k < 4; ++k) { q.fillRect (i.getX() + i.getWidth() * (float) k / 4 - 0.5f, r.getY(), 1.0f, r.getHeight()); q.fillRect (r.getX(), i.getY() + i.getHeight() * (float) k / 4 - 0.5f, r.getWidth(), 1.0f); } });
    const float px = f.getX() + f.getWidth() * param (false).base, py = f.getBottom() - f.getHeight() * param (true).base; const auto c = col::macro; g.setColour (c.withAlpha (dragging ? 0.55f : 0.3f)); g.fillRect (px - 0.5f, (float) box.getY(), 1.0f, (float) box.getHeight()); g.fillRect ((float) box.getX(), py - 0.5f, (float) box.getWidth(), 1.0f);
    g.setColour (c.withAlpha (0.22f)); g.fillEllipse (px - 9, py - 9, 18, 18); g.setColour (c); g.fillEllipse (px - 5, py - 5, 10, 10); g.setColour (col::text); g.drawEllipse (px - 5, py - 5, 10, 10, 1.2f);
}

//============================================================================== MonitorDock
MonitorDock::MonitorDock (Ui& u) : ui (u) { ui.tickers.add (this); }
MonitorDock::~MonitorDock() { ui.tickers.remove (this); }
void MonitorDock::sync()
{
    if (ui.proc.showPad != (pad != nullptr)) { pad.reset(); if (ui.proc.showPad) { pad = std::make_unique<XYPad> (ui); addAndMakeVisible (*pad); } }
    if (ui.proc.showScope != (scope != nullptr)) { scope.reset(); if (ui.proc.showScope) { scope = std::make_unique<ScopeView> (ui); addAndMakeVisible (*scope); } }
    const int guard = scope != nullptr ? ui.rack.protection() : 0; if (guard != shownGuard) { shownGuard = guard; clip.reset(); if (guard != 0) { clip = std::make_unique<RollGraph> (ui, RollGraph::Spec { &ui.rack.guardTap, true, nullptr, [] { return -0.33f; }, col::link, guard == OutputGuard::softClip ? "Soft Clip" : "TP Limit" }); addAndMakeVisible (*clip); } }
    resized();
}
void MonitorDock::resized()
{
    auto r = getLocalBounds(); const bool column = getWidth() < 320; boxes[0] = boxes[1] = {}; auto inner = [] (Rectangle<int> b) { return b.reduced (7, 6); };
    if (column) { if (pad) { boxes[0] = scope ? r.removeFromTop ((r.getHeight() - 6) / 2) : r; pad->setBounds (inner (boxes[0])); if (scope) r.removeFromTop (6); } if (scope) { boxes[1] = r; auto s = inner (r); if (clip) { clip->setVisible (s.getHeight() > 170); if (clip->isVisible()) { clip->setBounds (s.removeFromBottom (s.getHeight() * 2 / 5)); s.removeFromBottom (6); } } scope->setBounds (s); } return; }
    if (pad) { boxes[0] = scope ? r.removeFromLeft (240) : r.withWidth (jmin (420, r.getWidth())); pad->setBounds (inner (boxes[0])); if (scope) r.removeFromLeft (6); }
    if (scope) { boxes[1] = r; auto s = inner (r); if (clip) { clip->setVisible (true); clip->setBounds (s.removeFromRight (jmax (180, s.getWidth() * 2 / 5)).withTrimmedTop (20).withTrimmedBottom (15)); s.removeFromRight (10); } scope->setBounds (s); }
}
void MonitorDock::paint (Graphics& g) { for (auto& b : boxes) if (! b.isEmpty()) col::surface (g, b.toFloat(), 6, col::panel); }
void MonitorDock::tick() { if (! any() || ! isShowing()) return; if (scope != nullptr && ui.rack.protection() != shownGuard) sync(); if (pad) pad->step(); if (scope) scope->step(); if (clip && clip->isVisible()) clip->step(); }
