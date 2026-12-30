#include "GranulatorView.h"
#include "LiveViews.h"

using namespace juce;

static bool isAudioFile (const String& f) { return File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"); }

//============================================================================== WaveImage
bool WaveImage::fit (int w, int h, Colour c, int tileWidth)
{
    if (w == W && h == H && c == colour && tileWidth == T) return false; W = w; H = h; T = tileWidth; colour = c; tiles.clear(); tiles.resize ((size_t) (W / T + 2)); for (auto& t : tiles) t.px.assign ((size_t) (T * H), 0); shade.resize ((size_t) (H * 9)); source = nullptr; epoch = -1; idle = false;
    // Ready-made colours per row: 9 coverage steps (soft edge), bright in the middle, pale at the ends
    for (int y = 0; y < H; ++y) for (int k = 0; k < 9; ++k)
    {
        const float a = (float) k / 8 * (0.72f - 0.34f * std::abs ((float) y + 0.5f - (float) H * 0.5f) / ((float) H * 0.5f)); auto q = [a] (float x) { return (int) (x * a * 255 + 0.5f); };
        shade[(size_t) (y * 9 + k)] = (q (1) << 24) | (q (c.getFloatRed()) << 16) | (q (c.getFloatGreen()) << 8) | q (c.getFloatBlue());
    }
    return true;
}
void WaveImage::column (int64 at, float peak)
{
    const auto n = (int64) tiles.size(), i = (at >= 0 ? at : at - T + 1) / T; auto& t = tiles[(size_t) (((i % n) + n) % n)]; if (! t.used || t.index != i) { t.used = true; t.index = i; std::fill (t.px.begin(), t.px.end(), 0); } t.dirty = true; const auto x = (int) (at - i * T);
    const float mid = (float) H * 0.5f, reach = jmax (0.6f, std::pow (jlimit (0.0f, 1.0f, peak), 0.75f) * (mid - 1));      // exponential curve: quiet sounds stay visible
    const int a = jmax (0, (int) std::floor (mid - reach) - 1), b = jmin (H, (int) std::ceil (mid + reach) + 1), full0 = (int) std::ceil (mid - reach) + 1, full1 = (int) std::floor (mid + reach) - 1; auto* d = t.px.data() + x; const int* s = shade.data(); for (int y = 0; y < a; ++y) d[y * T] = 0; for (int y = b; y < H; ++y) d[y * T] = 0;
    for (int y = a; y < b; ++y) { if (y == full0 && full1 > full0) for (; y < full1; ++y) d[y * T] = s[y * 9 + 8]; const float cover = jlimit (0.0f, 1.0f, reach - std::abs ((float) y + 0.5f - mid) + 0.5f); d[y * T] = s[y * 9 + (int) (cover * 8 + 0.5f)]; }
}
bool WaveImage::live (const Granulator& g, int w, int h, Colour c)
{
    if (w < 8 || h < 8) return false; const bool fresh = fit (w, h, c, w > 640 ? 128 : 64) || source != &g || epoch != g.waveEpoch.load(); source = &g; epoch = g.waveEpoch.load(); constexpr int B = Granulator::liveBins;
    const auto total = (int64) g.binTotal.load (std::memory_order_acquire); const double per = (double) W / B; const auto newest = (int64) std::floor ((double) total * per), was = first + W; const int shift = fresh || idle || newest < was ? W : (int) jmin ((int64) W, newest - was); if (shift <= 0 || (idle && newest == was)) return false;

    first = newest - W; std::vector<float> peaks ((size_t) shift); bool empty = true;
    for (int i = 0; i < shift; ++i)
    {
        const auto a = newest - shift + i; float m = 0; if (a >= 0) { const auto lo = jmax ((int64) 0, total - B, (int64) std::floor ((double) a / per)), hi = jmin (total - 1, jmax (lo, (int64) std::ceil ((double) (a + 1) / per) - 1)); for (auto k = lo; k <= hi; ++k) m = jmax (m, g.bins[k & (B - 1)].load (std::memory_order_relaxed)); }
        peaks[(size_t) i] = m; empty &= m < 1.0e-4f;
    }
    // In silence nothing is drawn once the screen has emptied; when sound returns the whole window is rebuilt
    if (empty) { bool all = true; for (auto& b : g.bins) all &= b.load (std::memory_order_relaxed) < 1.0e-4f; if (all && idle) return false; idle = all; if (all) for (int i = 0; i < W - shift; ++i) column (first + i, 0); } else idle = false;
    for (int i = 0; i < shift; ++i) column (newest - shift + i, peaks[(size_t) i]); return true;
}
bool WaveImage::file (const GrainSample& s, int w, int h, Colour c)
{
    if (w < 8 || h < 8) return false; const bool same = ! fit (w, h, c, 512) && source == &s; if (same) return false; source = &s; first = 0; const auto n = (int64) s.overview.size();
    for (int x = 0; x < W; ++x) { float m = 0; const auto lo = (int64) x * n / W, hi = jmax (lo + 1, ((int64) x + 1) * n / W); for (auto k = lo; k < hi && k < n; ++k) m = jmax (m, s.overview[(size_t) k]); column (x, m); } return true;
}
// area's top-left corner has to land on a whole screen pixel, or seams show between the tiles
void WaveImage::draw (Graphics& g, Rectangle<float> area, float scale)
{
    if (source == nullptr) return; const Graphics::ScopedSaveState ss (g); g.reduceClipRegion (area.getSmallestIntegerContainer()); g.setOpacity (1.0f);
    for (auto& t : tiles)
    {
        const auto x = t.index * T - first; if (! t.used || x <= -T || x >= W) continue; if (! t.im.isValid()) { t.im = Image (Image::ARGB, T, H, true); t.dirty = true; }
        if (t.dirty) { t.dirty = false; Image::BitmapData bits (t.im, Image::BitmapData::writeOnly); for (int y = 0; y < H; ++y) std::memcpy (bits.getLinePointer (y), t.px.data() + y * T, (size_t) T * sizeof (int)); }
        g.drawImageTransformed (t.im, AffineTransform::scale (1.0f / scale).translated (area.getX() + (float) x / scale, area.getY()));
    }
}

//============================================================================== GrainView
GrainView::GrainView (Ui& u, Granulator& gr, bool big) : ui (u), g (gr), keep (&gr), large (big)
{
    setTooltip ("Drag: position.  Drag an edge of the bright zone (or Shift + drag): spray.  Drop an audio file, or double-click to load one.  Right-click: menu"); if (large) setOpaque (true); /* the editor behind must not repaint every frame */ else { addAndMakeVisible (expand); expand.onClick = [this] { if (ui.expand) ui.expand (&g); }; }
}
void GrainView::resized() { expand.setBounds (getWidth() - 20, 2, 18, 18); shown = 0; }
bool GrainView::sampleMode() const { auto* p = g.params[Granulator::mode].get(); return p->def.toValue (p->base) > 0.5f; }
bool GrainView::frozen() const { return ! sampleMode() && g.params[Granulator::frz]->live.load() >= 0.5f; }
Param& GrainView::placeParam() const { return *g.params[sampleMode() ? Granulator::fpos : Granulator::pos]; }
float GrainView::seconds() const { const auto s = g.getSample(); return sampleMode() && s != nullptr ? (float) s->l.size() / (float) s->rate : Granulator::liveSecs; }
Rectangle<float> GrainView::plot() const { const auto r = getLocalBounds().toFloat(); return large ? r.reduced (10, 8).withTrimmedBottom (13) : r.reduced (3, 3); }
float GrainView::start() const { auto& p = placeParam(); const float v = p.def.toValue (p.live.load()); return sampleMode() ? v : 1 - v / (Granulator::liveSecs * 1000); }
float GrainView::head() const { const float s = g.scanUi.load(), h = start() + s; return exactlyEqual (s, 0.0f) ? h : h - std::floor (h); }
float GrainView::reach() const { auto& p = sprayParam(); return p.def.toValue (p.live.load()) * Granulator::spraySecs / seconds(); }

bool GrainView::isInterestedInFileDrag (const StringArray& f) { return f.size() > 0 && isAudioFile (f[0]); }
void GrainView::filesDropped (const StringArray& f, int, int) { over = false; for (auto& x : f) if (isAudioFile (x)) { load (File (x)); break; } repaint(); }
void GrainView::load (const File& f)
{
    const auto err = g.loadFile (f); if (err.isNotEmpty()) { ui.error ("Could not open audio file", f.getFileName() + ": " + err); return; } g.params[Granulator::mode]->setByUser (1); ui.rack.commit(); repaint();
}
void GrainView::unload() { g.removeSample(); ui.rack.commit(); repaint(); }
void GrainView::choose()
{
    auto from = g.wantedFile().getParentDirectory(); if (! from.isDirectory()) from = File::getSpecialLocation (File::userMusicDirectory); chooser = std::make_unique<FileChooser> ("Choose an audio file", from, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [s = Component::SafePointer<GrainView> (this)] (const FileChooser& c) { if (s && c.getResult().existsAsFile()) s->load (c.getResult()); });
}
PopupMenu GrainView::menu()
{
    PopupMenu m; const Component::SafePointer<GrainView> s (this); m.addItem ("Load audio file...", [s] { if (s) s->choose(); }); m.addItem ("Remove file", g.wantedFile() != File(), false, [s] { if (s) s->unload(); }); if (! large) { m.addSeparator(); m.addItem ("Open large editor", [s] { if (s && s->ui.expand) s->ui.expand (&s->g); }); } return m;
}

//------------------------------------------------------------------------------ mouse
GrainView::Part GrainView::partAt (Point<float> m) const
{
    if (sampleMode() && g.getSample() == nullptr) return none; const float h = xOf (head()), w = reach() * plot().getWidth(), grip = large ? 6.0f : 4.0f;
    if (w > grip * 1.5f && (std::abs (m.x - (h - w)) < grip || (sampleMode() && std::abs (m.x - (h + w)) < grip))) return spray; return position;
}
void GrainView::set (Point<float> m, bool first)
{
    const auto p = plot(); const float at = jlimit (0.0f, 1.0f, (m.x - p.getX()) / jmax (1.0f, p.getWidth()));
    if (held == position) { placeParam().setValue (sampleMode() ? at : (1 - at) * Granulator::liveSecs * 1000.0f); return; } if (first) return;
    if (relative) sprayParam().setBase (grabSpray + (m.x - grabX) / 160.0f); else sprayParam().setValue (std::abs (at - head()) * seconds() / Granulator::spraySecs);
}
void GrainView::mouseMove (const MouseEvent& e) { const auto h = partAt (e.position); if (h != hover) { hover = h; setMouseCursor (h == spray ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor); repaint(); } }
void GrainView::mouseExit (const MouseEvent&) { if (held == none && hover != none) { hover = none; repaint(); } }
void GrainView::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { menu().showMenuAsync (PopupMenu::Options()); return; } if (e.getNumberOfClicks() > 1 || (sampleMode() && g.getSample() == nullptr)) { choose(); return; }
    relative = e.mods.isShiftDown(); held = relative ? spray : partAt (e.position); grabX = e.position.x; grabSpray = sprayParam().base; if (held == none) return; (held == position ? placeParam() : sprayParam()).gesture (true); set (e.position, true); repaint();
}
void GrainView::mouseDrag (const MouseEvent& e) { if (held != none) { set (e.position, false); refresh(); } }
void GrainView::mouseUp (const MouseEvent&) { if (held == none) return; (held == position ? placeParam() : sprayParam()).gesture (false); held = none; ui.rack.commit(); repaint(); }

//------------------------------------------------------------------------------ drawing
String GrainView::timeText (float at) const { if (sampleMode()) { const float t = at * seconds(); return String (t, t < 10 ? 2 : 1) + " s"; } const float ms = (1 - at) * Granulator::liveSecs * 1000; return ms >= 1000 ? "-" + String (ms / 1000, 2) + " s" : "-" + String (roundToInt (ms)) + " ms"; }

void GrainView::refresh()
{
    if (! onScreen (*this)) return; g.feed.store ((int) (g.sr * 0.25), std::memory_order_relaxed); const auto p = plot(); const int w = (int) std::ceil (p.getWidth() * scale), h = (int) std::ceil (p.getHeight() * scale); const auto s = g.getSample(); const bool smp = sampleMode(); const auto c = col::category ("Time");
    const bool moved = smp ? s != nullptr && wave.file (*s, w, h, c) : wave.live (g, w, h, c);
    Key k; k << (smp ? 1 : 0) << (s != nullptr ? 1 : 0) << (g.gateUi.load() ? 1 : 0) << (frozen() ? 1 : 0) << (int) hover << (int) held << start() << head() << reach() << (int) g.wantedFile().hashCode(); for (int i = 0; i < Granulator::G; ++i) if (const float a = g.grainAmp[i].load (std::memory_order_relaxed); a > 0) k << i << a << g.grainPos[i].load (std::memory_order_relaxed);
    if (moved || k.h != shown) { shown = k.h; repaint(); }
}
void GrainView::still (Graphics& c) const
{
    const auto r = getLocalBounds().toFloat(), p = plot(); if (large) c.fillAll (col::panel); c.setColour (col::line); c.fillRoundedRectangle (r, 4); if (sampleMode() && g.getSample() == nullptr) return; const float len = seconds(); float step = 1; if (sampleMode()) for (float s : { 0.05f, 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 15.0f, 30.0f }) { step = s; if (len / s <= (large ? 10.5f : 4.5f)) break; }
    c.setFont (monoFont (9.0f)); for (int i = 0; (float) i * step <= len + 0.001f; ++i)
    {
        const float at = sampleMode() ? (float) i * step / len : 1 - (float) i * step / len, x = xOf (at); c.setColour (col::text.withAlpha (0.07f)); c.fillRect (x - 0.5f, p.getY(), 1.0f, p.getHeight());
        if (large) { const String t = sampleMode() ? String ((float) i * step, step < 0.1f ? 2 : step < 1 ? (exactlyEqual (step, 0.25f) ? 2 : 1) : 0) + " s" : i == 0 ? String ("now") : "-" + String (i) + " s"; c.setColour (col::dim); c.drawText (t, Rectangle<float> (jlimit (r.getX() + 4, r.getRight() - 44, x - 20), p.getBottom() + 5, 40, 11), Justification::centred, false); }
    }
    c.setColour (col::text.withAlpha (0.10f)); c.fillRect (p.getX(), p.getCentreY() - 0.5f, p.getWidth(), 1.0f); if (large) { c.setColour (col::dim.withAlpha (0.7f)); c.drawText ("L", Rectangle<float> (p.getRight() - 12, p.getY() + 1, 10, 11), Justification::centredRight, false); c.drawText ("R", Rectangle<float> (p.getRight() - 12, p.getBottom() - 12, 10, 11), Justification::centredRight, false); }
}

void GrainView::paint (Graphics& c)
{
    if (const float s = jmax (1.0f, c.getInternalContext().getPhysicalPixelScaleFactor()); ! exactlyEqual (s, scale)) { scale = s; refresh(); } const auto p = plot(); const auto colour = col::category ("Time"); const bool smp = sampleMode(); const auto s = g.getSample();
    Key k; k << (smp ? 1 : 0) << seconds() << (s != nullptr ? 1 : 0) << col::line << col::text << col::dim << col::panel; back.draw (c, getLocalBounds(), k, [this] (Graphics& q) { still (q); });
    if (smp && s == nullptr)
    {
        const bool missing = g.wantedFile() != File(); c.setColour (missing ? col::warn : col::dim); c.setFont (uiFont (large ? 14.0f : 11.5f)); c.drawFittedText (missing ? g.wantedFile().getFileName() + " not found" : large ? "Drop an audio file here, or click to load one" : "Drop audio file\nor click to load", getLocalBounds().reduced (6), Justification::centred, 3);
    }
    else
    {
        const float at = head(), w = reach(), lo = at - w, hi = smp ? at + w : at; const bool wraps = smp || frozen(), hotSpray = held == spray || (held == none && hover == spray);
        auto zone = [&] (float a, float b) { a = jlimit (0.0f, 1.0f, a); b = jlimit (0.0f, 1.0f, b); if (b > a) c.fillRect (Rectangle<float>::leftTopRightBottom (xOf (a), p.getY(), xOf (b), p.getBottom())); };
        c.setColour (colour.withAlpha (hotSpray ? 0.30f : 0.20f)); zone (lo, hi); if (wraps && hi - lo < 1) { if (lo < 0) zone (lo + 1, 1); if (hi > 1) zone (0, hi - 1); }
        { auto* top = getTopLevelComponent(); const auto o = top->getLocalPoint (this, p.getPosition()) * scale; wave.draw (c, p + Point<float> (std::round (o.x) - o.x, std::round (o.y) - o.y) / scale, scale); } c.setColour (colour.interpolatedWith (col::text, 0.35f).withAlpha (hotSpray ? 1.0f : 0.65f)); for (float x : { lo, smp ? hi : lo }) if (w * p.getWidth() > 2) { if (wraps) x -= std::floor (x); if (x >= 0 && x <= 1) c.fillRect (xOf (x) - 0.5f, p.getY(), hotSpray ? 1.5f : 1.0f, p.getHeight()); }

        const float size = large ? 2.3f : 1.15f;
        for (int i = 0; i < Granulator::G; ++i)
        {
            const float a = g.grainAmp[i].load (std::memory_order_relaxed); if (a <= 0) continue; const float rate = g.grainRate[i].load (std::memory_order_relaxed), semis = 12 * std::log2 (jmax (0.02f, std::abs (rate))), x = xOf (jlimit (0.0f, 1.0f, g.grainPos[i].load (std::memory_order_relaxed))), y = p.getCentreY() + g.grainPan[i].load (std::memory_order_relaxed) * p.getHeight() * 0.42f;
            const auto tint = semis >= 0 ? col::macro.interpolatedWith (col::text, jmin (0.75f, semis / 24)) : col::macro.interpolatedWith (colour, jmin (0.9f, -semis / 24)); const float d = (2.6f + 3.6f * a) * size, tail = jlimit (3.0f, 22.0f, 7 * std::sqrt (std::abs (rate))) * size * (rate < 0 ? 1.0f : -1.0f);
            c.setColour (tint.withAlpha (0.15f + 0.45f * a)); c.fillRect (Rectangle<float> (jmin (x, x + tail), y - 0.6f * size, std::abs (tail), 1.2f * size)); if (large) { c.setColour (tint.withAlpha (0.16f * a)); c.fillEllipse (x - d * 1.2f, y - d * 1.2f, d * 2.4f, d * 2.4f); } c.setColour (col::line.withAlpha (0.55f)); c.fillEllipse (x - d * 0.5f - 1, y - d * 0.5f - 1, d + 2, d + 2); c.setColour (tint.withAlpha (0.45f + 0.55f * a)); c.fillEllipse (x - d * 0.5f, y - d * 0.5f, d, d);
        }

        // Position setting: handle at the top. While a scan runs, the current place is a separate line
        const float x0 = jlimit (p.getX(), p.getRight() - 1, xOf (start())), xh = jlimit (p.getX(), p.getRight() - 1, xOf (at)); const bool apart = std::abs (x0 - xh) > 1; if (apart) { c.setColour (col::text.withAlpha (0.40f)); c.fillRect (x0, p.getY(), 1.0f, p.getHeight()); }
        c.setColour (col::text); c.fillRect (xh, p.getY(), 1.0f, p.getHeight()); { Path t; const float n = large ? 5.0f : 3.5f; t.addTriangle (x0 + 0.5f - n, p.getY() - 1, x0 + 0.5f + n, p.getY() - 1, x0 + 0.5f, p.getY() + n * 1.3f); c.fillPath (t); }

        // Text: at the top the held setting's value, the file name or FROZEN; at the bottom what it is waiting for. Drawn from an image until the text changes
        String top, low; Colour ink = col::text; if (held != none) top = held == position ? "Position " + timeText (start()) : "Spray " + sprayParam().def.text (sprayParam().base); else if (smp && ! large) { top = s->file.getFileNameWithoutExtension(); ink = col::text.withAlpha (0.85f); } else if (frozen()) { top = "FROZEN"; ink = col::macro; }
        if (smp && ! g.gateUi.load()) low = roundToInt (g.params[Granulator::trig]->def.toValue (g.params[Granulator::trig]->base)) == 2 ? "Waiting for a MIDI note" : "Starts when FL plays";
        if (const auto area = getLocalBounds().reduced (large ? 14 : 6, large ? 9 : 3).withTrimmedRight (18).withTrimmedBottom (large ? 14 : 0); (top + low).isNotEmpty() && ! area.isEmpty())
        {
            Key w; w << top.hashCode() << low.hashCode() << ink << col::line << col::dim; note.draw (c, area, w, [&] (Graphics& q)
            {
                const auto f = monoFont (large ? 11.0f : 9.5f); const float h = large ? 15.0f : 12.0f, W = (float) area.getWidth(); q.setFont (f); auto label = [&] (const String& t, float y, Colour k) { if (t.isEmpty()) return; const Rectangle<float> box (0, y, jmin (W, GlyphArrangement::getStringWidth (f, t) + 8), h); q.setColour (col::line.withAlpha (0.72f)); q.fillRoundedRectangle (box, 3); q.setColour (k); q.drawText (t, box.reduced (4, 0), Justification::centredLeft, true); };
                label (top, 0, ink); label (low, (float) area.getHeight() - h, col::dim);
            });
        }
    }
    if (over) { c.setColour (col::macro); c.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1), 4, 2); }
}

//============================================================================== large editor
GranulatorEditor::GranulatorEditor (Ui& u, Module::Ptr m) : ModuleEditor (u, m), wave (u, static_cast<Granulator&> (*m), true),
    rows (u, *m, { { "Source", { Granulator::mode, Granulator::trig, Granulator::pos, Granulator::fpos, Granulator::spray, Granulator::scan, Granulator::frz } }, { "Grains", { Granulator::ssync, Granulator::size, Granulator::sdiv, Granulator::dens, Granulator::window } }, { "Pitch", { Granulator::pitch, Granulator::prnd, Granulator::midi, Granulator::rev, Granulator::spread } }, { "Filter", { Granulator::flt, Granulator::cut, Granulator::res } }, { "Out", { Granulator::fb, Granulator::mixp } } }, col::category ("Time")), g (static_cast<Granulator&> (*m))
{
    addAndMakeVisible (wave); addAndMakeVisible (rows); rows.onChange = [this] { resized(); }; addAndMakeVisible (file); file.setButtonText ("Load file..."); file.setTooltip ("Play grains from an audio file (or drop one here)"); file.onClick = [this] { wave.choose(); }; addChildComponent (remove); remove.setButtonText ("Remove file"); remove.onClick = [this] { wave.unload(); };
}
void GranulatorEditor::update() { rows.update(); wave.refresh(); remove.setVisible (g.wantedFile() != File()); }
String GranulatorEditor::info() const { if (! wave.sampleMode()) return "Live: the last " + String (roundToInt (Granulator::liveSecs)) + " seconds"; const auto s = g.getSample(); return s == nullptr ? String ("Sample: no file") : s->file.getFileName() + ", " + String (wave.seconds(), 2) + " s"; }
void GranulatorEditor::layout (Rectangle<int> h, Rectangle<int> r) { file.setBounds (h.removeFromRight (92).reduced (2, 3)); remove.setBounds (h.removeFromRight (98).reduced (2, 3)); rows.setBounds (r.removeFromBottom (rows.heightFor (r.getWidth(), r.getHeight() - 90))); r.removeFromBottom (4); wave.setBounds (r); }
