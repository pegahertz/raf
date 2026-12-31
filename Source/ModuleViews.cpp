#include "ProEqView.h"
#include "TimeShaperView.h"
#include "GranulatorView.h"
#include "SpectralView.h"
#include "LiveViews.h"

using namespace juce;

std::unique_ptr<ModuleView> createModuleView (Ui& ui, Module* m)
{
    if (auto* g = dynamic_cast<Granulator*> (m)) return std::make_unique<GrainView> (ui, *g); if (auto* s = dynamic_cast<Spectral*> (m)) return std::make_unique<SpectralView> (ui, *s);
    if (auto* q = dynamic_cast<ProEq*> (m)) return std::make_unique<ProEqView> (ui, *q); if (auto* t = dynamic_cast<TimeShaper*> (m)) return std::make_unique<TimeShaperView> (ui, *t);
    if (m->type == "tgate") return std::make_unique<GateView> (ui, *m); if (m->live() != nullptr) return std::make_unique<DynView> (ui, *m); return nullptr;
}
std::unique_ptr<ModuleEditor> createModuleEditor (Ui& ui, Module* m)
{
    if (dynamic_cast<ProEq*> (m) != nullptr) return std::make_unique<ProEqEditor> (ui, m); if (dynamic_cast<TimeShaper*> (m) != nullptr) return std::make_unique<TimeShaperEditor> (ui, m); if (dynamic_cast<Granulator*> (m) != nullptr) return std::make_unique<GranulatorEditor> (ui, m); if (dynamic_cast<Spectral*> (m) != nullptr) return std::make_unique<SpectralEditor> (ui, m); return nullptr;
}
bool hasModuleEditor (const Module& m) { return m.type == "proeq" || m.type == "tshape" || m.type == "grain" || m.type == "spect"; }
bool paramShown (const Node& n, const Param& p)
{
    if (p.def.hidden || ! p.exposed) return false; if (p.def.condId.isEmpty()) return true; auto* c = n.find (p.def.condId); return c == nullptr || p.def.condMet ((int) c->def.toValue (c->base));
}

//============================================================================== ParamRows
ParamRows::ParamRows (Ui& u, Module& mod, std::vector<Group> g, Colour c) : ui (u), m (mod), groups (std::move (g)), colour (c) { rebuild(); }
int ParamRows::state() const { int h = 17; for (auto& g : groups) for (int i : g.params) h = h * 31 + (paramShown (m, *m.params[i]) ? 1 : 0); return h; }
void ParamRows::update() { if (state() != shown) { rebuild(); if (onChange) onChange(); } }
void ParamRows::rebuild()
{
    shown = state(); controls.clear(); boxes.clear();
    for (int k = 0; k < (int) groups.size(); ++k) { Box b; b.group = k; b.first = controls.size(); for (int i : groups[(size_t) k].params) if (paramShown (m, *m.params[i])) { auto* c = controls.add (new ParamControl (ui, &m, m.params[i])); c->accent = colour; addAndMakeVisible (c); ++b.count; } if (b.count > 0) boxes.push_back (b); }
    resized(); repaint();
}
// Arranged into rows without splitting groups
void ParamRows::arrange (int width) { int x = 0, row = 0; for (auto& b : boxes) { const int w = b.count * cell; if (x > 0 && x + gap + w > width) { ++row; x = 0; } b.row = row; x += (x > 0 ? gap : 0) + w; } rowsUsed = row + 1; }
int ParamRows::heightFor (int width, int most) { arrange (width); rowH = jlimit (46, titleH + 62, most / rowsUsed); return rowsUsed * rowH; }
void ParamRows::resized()
{
    arrange (getWidth()); titles.clear(); const bool named = rowH >= titleH + 50; for (int row = 0; row < rowsUsed; ++row)
    {
        int n = 0, k = 0; for (auto& b : boxes) if (b.row == row) { n += b.count; ++k; } const int w = jlimit (44, 72, (getWidth() - (k - 1) * gap) / jmax (1, n)); int x = 0;
        for (auto& b : boxes) if (b.row == row) { titles.push_back (named ? Rectangle<int> (x, row * rowH, b.count * w, titleH) : Rectangle<int>()); for (int i = 0; i < b.count; ++i) controls[b.first + i]->setBounds (x + i * w, row * rowH + (named ? titleH : 0), w, rowH - (named ? titleH : 0)); x += b.count * w + gap; }
    }
}
void ParamRows::paint (Graphics& g)
{
    g.setFont (monoFont (9.0f)); for (size_t i = 0; i < titles.size() && i < boxes.size(); ++i) if (const auto t = titles[i].toFloat(); ! t.isEmpty()) { const String s = String (groups[(size_t) boxes[i].group].name).toUpperCase(); const float w = GlyphArrangement::getStringWidth (monoFont (9.0f), s); g.setColour (colour.interpolatedWith (col::text, 0.4f)); g.drawText (s, t.withTrimmedLeft (6), Justification::centredLeft, false); g.setColour (col::track.withAlpha (0.5f)); g.fillRect (t.getX() + w + 12, t.getCentreY(), jmax (0.0f, t.getWidth() - w - 14), 1.0f); }
}

//============================================================================== ModuleEditor
ModuleEditor::ModuleEditor (Ui& u, Module::Ptr m) : module (std::move (m)), ui (u)
{
    setOpaque (true); addAndMakeVisible (power); addAndMakeVisible (close); addAndMakeVisible (delta); delta.onClick = [this] { module->delta = ! module->delta; }; power.onColour = activeTheme.ledForModules ? col::led : col::category (getModuleCategory (module->type)); power.onClick = [this] { module->bypass = ! module->bypass; ui.rack.commit(); }; close.onClick = [this] { if (onClose) onClose(); }; ui.tickers.add (this);
}
ModuleEditor::~ModuleEditor() { ui.tickers.remove (this); }
void ModuleEditor::tick() { if (! isVisible()) return; power.setToggleState (! module->bypass, dontSendNotification); delta.setToggleState (module->delta, dontSendNotification); if (const auto s = info(); s != told) { told = s; repaint (0, 0, getWidth(), headerH); } update(); }
void ModuleEditor::resized() { auto r = getLocalBounds().reduced (6, 0); auto h = r.removeFromTop (headerH); close.setBounds (h.removeFromRight (24)); delta.setBounds (h.removeFromRight (24)); power.setBounds (h.removeFromLeft (22)); h.removeFromRight (4); layout (h, r.withTrimmedBottom (6)); }
void ModuleEditor::paint (Graphics& g)
{
    g.fillAll (col::bg); const auto r = getLocalBounds().toFloat(); col::surface (g, r, 6, col::panel); g.setColour (col::category (getModuleCategory (module->type)).withAlpha (0.7f)); g.drawRoundedRectangle (r.reduced (0.5f), 6, 1); g.setColour (col::text); g.setFont (uiFont (14, true)); const int w = roundToInt (GlyphArrangement::getStringWidth (uiFont (14, true), module->name));
    g.drawText (module->name, 32, 0, w + 6, headerH, Justification::centredLeft); g.setColour (col::dim); g.setFont (monoFont (10.0f)); g.drawText (info(), 32 + w + 16, 0, jmax (0, getWidth() / 2 - w - 40), headerH, Justification::centredLeft, true);
}

//============================================================================== StepGrid
Rectangle<float> StepGrid::cell (Rectangle<float> p, int steps, int i) { const float w = p.getWidth() / (float) steps, gap = w >= 12 ? 3.0f : w >= 7 ? 2.0f : 1.0f; return { p.getX() + (float) i * w + gap * 0.5f, p.getY(), jmax (1.0f, w - gap), p.getHeight() }; }
int StepGrid::stepAt (Rectangle<int> box, int steps, float x) { const auto p = plot (box); return jlimit (0, steps - 1, (int) ((x - p.getX()) / jmax (1.0f, p.getWidth()) * (float) steps)); }
float StepGrid::valueAt (Rectangle<int> box, float y, bool bipolar) { const auto p = plot (box); const float v = jlimit (0.0f, 1.0f, (p.getBottom() - y) / jmax (1.0f, p.getHeight())); return v < 0.03f ? 0.0f : v > 0.97f ? 1.0f : bipolar && std::abs (v - 0.5f) < 0.03f ? 0.5f : v; }
Rectangle<int> StepGrid::column (Rectangle<int> box, int steps, int i) { const auto p = plot (box); const float w = p.getWidth() / (float) steps; return Rectangle<float> (p.getX() + (float) i * w - 3, (float) box.getY(), w + 6, (float) box.getHeight()).getSmallestIntegerContainer().getIntersection (box); }
void StepGrid::line (int from, float a, int to, float b, const std::function<void (int, float)>& set)
{
    if (from == to) { set (to, b); return; } const int d = to > from ? 1 : -1; for (int k = from + d;; k += d) { set (k, a + (b - a) * (float) (k - from) / (float) (to - from)); if (k == to) break; }
}
static float stepY (Rectangle<float> p, float v) { return p.getBottom() - 2 - v * (p.getHeight() - 2); }      // top edge of the top line

void StepGrid::still (Graphics& g, Rectangle<int> box, const Look& k) const
{
    const auto r = box.toFloat(), p = plot (box); const int n = k.steps; const float w = p.getWidth() / (float) n; g.setColour (col::line); g.fillRoundedRectangle (r, 4);
    // Beat blocks and grid
    for (int i = 4; i < n; i += 8) { g.setColour (col::text.withAlpha (0.035f)); g.fillRect (Rectangle<float> (p.getX() + (float) i * w, p.getY(), (float) jmin (4, n - i) * w, p.getHeight())); }
    for (int i = 1; i < n; ++i) { g.setColour (col::text.withAlpha (i % 4 == 0 ? 0.13f : 0.045f)); g.fillRect (p.getX() + (float) i * w - 0.5f, p.getY(), 1.0f, p.getHeight()); }
    const float base = k.bipolar ? stepY (p, 0.5f) + 1 : p.getBottom();
    for (float v : { 0.25f, 0.5f, 0.75f }) { const bool axis = k.bipolar && v == 0.5f; g.setColour (col::text.withAlpha (axis ? 0.32f : 0.075f)); g.fillRect (p.getX(), stepY (p, v) + 0.5f, p.getWidth(), 1.0f); }
    if (p.getBottom() < r.getBottom() - 8) { g.setFont (monoFont (8.0f)); for (int i = 0; i < n; i += 4) { g.setColour (col::dim); g.drawText (String (i + 1), Rectangle<float> (cell (p, n, i).getX(), p.getBottom() + 1, jmax (12.0f, 4 * w - 2), 10), Justification::centredLeft, false); } }
    // Steps
    for (int i = 0; i < n; ++i)
    {
        const float v = jlimit (0.0f, 1.0f, k.value (i)), y = stepY (p, v); const auto c = cell (p, n, i); const bool empty = k.bipolar ? std::abs (v - 0.5f) < 0.004f : v < 0.004f; if (empty) { g.setColour (k.colour.withAlpha (0.38f)); g.fillRect (c.getX(), y + 0.5f, c.getWidth(), 1.0f); continue; }
        const float top = jmin (y, base), bottom = jmax (y + 2, base); if (bottom - top > 2.5f) { g.setGradientFill (ColourGradient (k.colour.withAlpha (0.27f), 0, y + 1, k.colour.withAlpha (0.04f), 0, base, false)); g.fillRoundedRectangle (c.getX(), top, c.getWidth(), bottom - top, 1.5f); }
        g.setColour (k.colour); g.fillRoundedRectangle (c.getX(), y, c.getWidth(), 2.0f, 1.0f);
    }
    // Glide: the curve that is really sent out
    if (k.curve) { Path q; const int N = jmax (2, (int) (p.getWidth() * 2)); for (int i = 0; i <= N; ++i) { const float t = (float) i / (float) N, y = stepY (p, jlimit (0.0f, 1.0f, k.curve (jmin (0.99999f, t)))) + 1; if (i == 0) q.startNewSubPath (p.getX(), y); else q.lineTo (p.getX() + t * p.getWidth(), y); } g.setColour (k.colour.withAlpha (0.22f)); g.strokePath (q, PathStrokeType (3.6f, PathStrokeType::curved)); g.setColour (k.colour.interpolatedWith (col::text, 0.55f)); g.strokePath (q, PathStrokeType (1.2f, PathStrokeType::curved)); }
}
void StepGrid::paint (Graphics& g, Rectangle<int> box, const Look& k, int playing)
{
    Key key; key << k.steps << (k.bipolar ? 1 : 0) << k.colour << col::line << col::text << col::dim; for (int i = 0; i < k.steps; ++i) key << k.value (i); if (k.curve) for (int i = 0; i < k.steps; ++i) key << k.curve (((float) i + 0.93f) / (float) k.steps) << k.curve (((float) i + 0.5f) / (float) k.steps);
    im.draw (g, box, key, [&] (Graphics& q) { still (q, box.withZeroOrigin(), k); }); if (playing < 0 || playing >= k.steps) return;
    const auto p = plot (box), c = cell (p, k.steps, playing); const float y = stepY (p, jlimit (0.0f, 1.0f, k.value (playing))); g.setGradientFill (ColourGradient (col::text.withAlpha (0.17f), 0, p.getY(), col::text.withAlpha (0.03f), 0, p.getBottom(), false)); g.fillRoundedRectangle (c, 1.5f);
    g.setColour (k.colour.withAlpha (0.30f)); g.fillRoundedRectangle (c.getX() - 1, y - 1.5f, c.getWidth() + 2, 5.0f, 2.5f); g.setColour (k.colour.interpolatedWith (col::text, 0.75f)); g.fillRoundedRectangle (c.getX(), y, c.getWidth(), 2.0f, 1.0f);
}

//============================================================================== GateView
GateView::GateView (Ui& u, Module& mm) : ui (u), m (mm), keep (&mm), first (mm.indexOf ("s0")) { setTooltip ("Click: step on / off. Drag: draw levels. Right-click: clear step"); }
int GateView::steps() const { auto* p = m.find ("len"); return jlimit (1, 16, roundToInt (p->def.toValue (p->base))); }
int GateView::current() const { const float ph = m.phaseUi.load(); return ph < 0 || m.bypass ? -1 : jmin (steps() - 1, (int) (ph * (float) steps())); }
void GateView::refresh()
{
    float s = (float) steps(); for (int i = 0; i < 16; ++i) s += m.params[first + i]->base.load() * (float) (i + 2); const int now = current(); if (! juce::exactlyEqual (s, shown)) { shown = s; playing = now; repaint(); return; }
    if (now != playing) { for (int i : { playing, now }) if (i >= 0) repaint (StepGrid::column (getLocalBounds(), steps(), i)); playing = now; }
}
void GateView::paint (Graphics& c) { grid.paint (c, getLocalBounds(), { steps(), false, col::category ("Dynamics"), [this] (int i) { return m.params[first + i]->base.load(); }, {} }, current()); }
void GateView::draw (Point<float> p)
{
    const int i = StepGrid::stepAt (getLocalBounds(), steps(), p.x); const float v = erasing ? 0.0f : StepGrid::valueAt (getLocalBounds(), p.y, false); StepGrid::line (last < 0 ? i : last, last < 0 ? v : lastV, i, v, [this] (int k, float x) { m.params[first + k]->setBase (x); }); last = i; lastV = v; refresh();
}
void GateView::mouseDown (const MouseEvent& e) { drawing = true; erasing = e.mods.isPopupMenu(); toggled = ! erasing; last = -1; if (erasing) draw (e.position); }
void GateView::mouseDrag (const MouseEvent& e) { if (! drawing || (toggled && e.getDistanceFromDragStart() < 4)) return; if (toggled) { toggled = false; draw (e.mouseDownPosition); } draw (e.position); }
void GateView::mouseUp (const MouseEvent& e)
{
    if (! drawing) return; drawing = false; if (toggled) { auto* p = m.params[first + StepGrid::stepAt (getLocalBounds(), steps(), e.position.x)].get(); p->setBase (p->base > 0.5f ? 0.0f : 1.0f); } ui.rack.commit();
}
//============================================================================== SplitBar
SplitBar::SplitBar (Ui& u) : ui (u)
{
    for (auto* p : ui.rack.split->params) { auto* k = knobs.add (new ParamControl (ui, ui.rack.split, p)); k->accent = col::macro; addAndMakeVisible (k); }
    addAndMakeVisible (count); count.setTooltip ("Number of bands: 3 or 4"); count.onClick = [this] { ui.rack.setBands (ui.rack.getBands() == 3 ? 4 : 3); ui.rack.commit(); };
    addAndMakeVisible (phase); phase.setTooltip ("Crossover.  Min Phase: no latency.  Lin Phase: no phase shift between bands, adds latency (reported to FL)"); phase.onClick = [this] { ui.rack.setLinearSplit (! ui.rack.linearSplit()); ui.rack.commit(); }; ui.tickers.add (this); sync();
}
SplitBar::~SplitBar() { ui.tickers.remove (this); }
String SplitBar::bandName (int bands, int i) { static const char* a[] { "LOW", "MID", "HIGH" }; static const char* b[] { "LOW", "LO-MID", "HI-MID", "HIGH" }; if (bands == kMidSide) return i == 0 ? "MID" : "SIDE"; return bands == 3 ? a[jlimit (0, 2, i)] : b[jlimit (0, 3, i)]; }
void SplitBar::sync() { const int b = ui.rack.getBands(); if (b <= kMidSide) return; count.setButtonText (String (b) + " Band"); swapped = ui.rack.playsLive() && ui.rack.linearSplit(); phase.setButtonText (swapped ? "LIVE: Min" : ui.rack.linearSplit() ? "Lin Phase" : "Min Phase"); phase.setToggleState (ui.rack.linearSplit(), dontSendNotification); for (int i = 0; i < knobs.size(); ++i) knobs[i]->setVisible (! ui.compact && i < b - 1); shown = -1; resized(); repaint(); }
void SplitBar::resized() { for (int i = 0; i < knobs.size(); ++i) knobs[i]->setVisible (! ui.compact && i < splits()); auto r = getLocalBounds().reduced (6, 2); count.setBounds (r.removeFromLeft (64).withSizeKeepingCentre (64, 24)); r.removeFromLeft (4); phase.setBounds (r.removeFromLeft (74).withSizeKeepingCentre (74, 24)); r.removeFromLeft (6); for (auto* k : knobs) if (k->isVisible()) k->setBounds (r.removeFromLeft (58)); }
Rectangle<float> SplitBar::axis() const { const int left = 6 + 64 + 4 + 74 + 6 + (ui.compact ? 0 : 58 * jmax (0, splits()) + 10); return getLocalBounds().withTrimmedLeft (left).reduced (6, ui.compact ? 4 : 8).toFloat(); }
float SplitBar::xOf (float hz) const { const auto a = axis(); return a.getX() + a.getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); }
float SplitBar::hzOf (float x) const { const auto a = axis(); return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, (x - a.getX()) / jmax (1.0f, a.getWidth()))); }
int SplitBar::nearest (float x) const { int best = -1; float d = 9; for (int i = 0; i < splits(); ++i) { auto* p = ui.rack.split->params[i].get(); const float q = std::abs (xOf (p->def.toValue (p->base)) - x); if (q < d) { d = q; best = i; } } return best; }
void SplitBar::tick() { if (! isVisible()) return; if (swapped != (ui.rack.playsLive() && ui.rack.linearSplit())) sync(); float s = 0; for (int i = 0; i < splits(); ++i) { auto* p = ui.rack.split->params[i].get(); s += (p->live.load() + p->base.load() * 0.7f) * (float) (i * 3 + 1); } if (! juce::exactlyEqual (s, shown)) { shown = s; repaint (axis().expanded (6).toNearestInt()); } }
void SplitBar::paint (Graphics& g)
{
    g.setColour (col::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6); const auto a = axis(); if (a.getWidth() < 40) return; g.setColour (col::line); g.fillRoundedRectangle (a, 4); g.setFont (monoFont (9.0f));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f }) { const float x = xOf (hz); g.setColour (col::track.withAlpha (0.6f)); g.fillRect (x, a.getY(), 1.0f, a.getHeight()); 
        // Text that collides with the split line moves to its other side; if there is no room there either, it is not written
        const auto t = hz >= 1000 ? String ((int) hz / 1000) + "k" : String ((int) hz); const float tw = GlyphArrangement::getStringWidth (monoFont (9.0f), t); auto freeAt = [&] (float x0) { float q = 0; for (int i = 0; i < splits(); ++i) { auto* p = ui.rack.split->params[i].get(); q = jmax (p->def.toValue (p->live), q * 1.25f); const float s = xOf (q); if (s > x0 - 4 && s < x0 + tw + 4) return false; } return x0 >= a.getX() && x0 + tw <= a.getRight(); };
        const float x0 = freeAt (x + 3) ? x + 3 : x - 3 - tw; if (! freeAt (x0)) continue; g.setColour (col::dim); g.drawText (t, Rectangle<float> (x0, a.getBottom() - 11, tw + 2, 10), Justification::centredLeft, false); }
    float prev = a.getX(); const int b = ui.rack.getBands(); float last = 0; for (int i = 0; i < b; ++i)
    {
        float x = a.getRight(); if (i < b - 1) { auto* p = ui.rack.split->params[i].get(); last = jmax (p->def.toValue (p->live), last * 1.25f); x = xOf (last); } 
        {   // In a narrow band the text shrinks first, then gets shorter
            auto n = bandName (b, i); const float room = x - prev - 8; float fh = 11; auto wide = [&] { return GlyphArrangement::getStringWidth (uiFont (fh, true), n); }; while (fh > 8.5f && wide() > room) fh -= 0.5f; if (wide() > room && n.containsChar ('-')) n = n.substring (0, 1) + n.fromFirstOccurrenceOf ("-", false, false).substring (0, 1);
            if (wide() <= room) { g.setColour (col::text); g.setFont (uiFont (fh, true)); g.drawText (n, Rectangle<float> (prev, a.getY(), x - prev, a.getHeight() - (ui.compact ? 10 : 9)), Justification::centred, false); }
        }
        if (i < b - 1) { g.setColour (col::macro); g.fillRoundedRectangle (x - 1.5f, a.getY() - 3, 3, a.getHeight() + 6, 1.5f); } prev = x;
    }
}
void SplitBar::mouseMove (const MouseEvent& e) { setMouseCursor (nearest (e.position.x) >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor); }
void SplitBar::mouseDown (const MouseEvent& e) { grabbed = e.mods.isPopupMenu() ? -1 : nearest (e.position.x); if (grabbed >= 0) ui.rack.split->params[grabbed]->gesture (true); }
void SplitBar::drag (float x)
{
    auto val = [this] (int i) { auto* p = ui.rack.split->params[i].get(); return p->def.toValue (p->base); }; float hz = hzOf (x); if (grabbed > 0) hz = jmax (hz, val (grabbed - 1) * 1.26f); if (grabbed < splits() - 1) hz = jmin (hz, val (grabbed + 1) / 1.26f); ui.rack.split->params[grabbed]->setValue (hz);
}
void SplitBar::mouseDrag (const MouseEvent& e) { if (grabbed >= 0) drag (e.position.x); }
void SplitBar::mouseUp (const MouseEvent&) { if (grabbed >= 0) { ui.rack.split->params[grabbed]->gesture (false); grabbed = -1; ui.rack.commit(); } }
