#include "UiCommon.h"
#include "BinaryData.h"

using namespace juce;

Colour col::source (const Rack& r, int id)
{
    if (id >= kMacroIdBase && id < kMacroIdBase + kNumMacros) return macro;
    int i = 0; for (auto* m : r.getModulators()) { if (m->id == id) return activeTheme.sources[i % 10]; ++i; } return dim;
}

Colour col::category (const String& c)
{
    static const StringArray names { "Filter", "Distortion", "Dynamics", "Modulation", "Pitch", "Time", "Utility" }; const int i = names.indexOf (c); return activeTheme.categories[i < 0 ? 7 : i];
}

void col::meter (Graphics& g, Rectangle<float> bar, float v, bool vertical, float hold)
{
    const float rad = jmin (bar.getWidth(), bar.getHeight()) * 0.35f; g.setColour (line); g.fillRoundedRectangle (bar, rad); if (v <= 0 && hold <= 0) return;
    ColourGradient gr (activeTheme.meters[0], bar.getX(), vertical ? bar.getBottom() : bar.getY(), activeTheme.meters[5], vertical ? bar.getX() : bar.getRight(), bar.getY(), false); for (int i = 1; i < 5; ++i) gr.addColour (i / 5.0, activeTheme.meters[i]);
    g.setGradientFill (gr); g.fillRoundedRectangle (vertical ? bar.withTop (bar.getBottom() - bar.getHeight() * v) : bar.withWidth (bar.getWidth() * v), rad);
    if (hold > 0.02f) { g.setColour (activeTheme.meters[jlimit (0, 5, (int) (hold * 5.99f))].brighter (0.35f)); if (vertical) g.fillRect (bar.getX(), jmax (bar.getY(), bar.getBottom() - bar.getHeight() * hold), bar.getWidth(), 1.5f); else g.fillRect (jmin (bar.getRight() - 1.5f, bar.getX() + bar.getWidth() * hold), bar.getY(), 1.5f, bar.getHeight()); }
}

bool Level::step (float peak)
{
    const float x = norm (peak), v0 = v, h0 = hold; v = jmax (x, v * 0.88f); if (v < 0.001f) v = 0;
    if (x >= hold) { hold = x; age = 0; } else if (++age > 40) hold = jmax (0.0f, hold - 0.015f); return std::abs (v - v0) + std::abs (hold - h0) > 0.002f;
}

void col::surface (Graphics& g, Rectangle<float> r, float radius, Colour c)
{
    g.setGradientFill (ColourGradient::vertical (c.brighter (0.045f), r.getY(), c.darker (0.05f), r.getBottom())); g.fillRoundedRectangle (r, radius);
    g.setColour (Colours::white.withAlpha (c.getPerceivedBrightness() > 0.5f ? 0.4f : 0.07f)); g.fillRect (r.getX() + radius, r.getY(), r.getWidth() - 2 * radius, 1.0f);
}

void col::frame (Graphics& g, Rectangle<float> r, float radius, float w, Colour c) { Path p; p.addRoundedRectangle (r, radius); p.addRoundedRectangle (r.reduced (w), jmax (0.0f, radius - w)); p.setUsingNonZeroWinding (false); g.setColour (c); g.fillPath (p); }

void col::glow (Graphics& g, const Path& p, Colour c, float w, float s)
{
    auto pass = [&] (float width, float alpha) { g.setColour (c.withMultipliedAlpha (alpha)); g.strokePath (p, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded)); };
    if (s > 0) { pass (w * 3.4f, 0.11f * s); pass (w * 2.0f, 0.2f * s); } pass (w, 1);
}

Faces::Faces()
    : mono (Typeface::createSystemTypefaceFor (BinaryData::JetBrainsMonoMedium_ttf, (size_t) BinaryData::JetBrainsMonoMedium_ttfSize)),
      medium (Typeface::createSystemTypefaceFor (BinaryData::SpaceGroteskMedium_ttf, (size_t) BinaryData::SpaceGroteskMedium_ttfSize)),
      bold (Typeface::createSystemTypefaceFor (BinaryData::SpaceGroteskBold_ttf, (size_t) BinaryData::SpaceGroteskBold_ttfSize)),
      logo (ImageFileFormat::loadFrom (BinaryData::raf_logo_png, (size_t) BinaryData::raf_logo_pngSize)) {}
Font uiFont (float h, bool b) { SharedResourcePointer<Faces> f; return Font (FontOptions (b ? f->bold : f->medium).withHeight (h * 1.06f)); }
Font monoFont (float h) { SharedResourcePointer<Faces> f; return Font (FontOptions (f->mono).withHeight (h)); }

float Ui::sourceValue (int id) const
{
    if (id >= kMacroIdBase && id < kMacroIdBase + kNumMacros) return rack.macroOut[id - kMacroIdBase].load(); for (auto* m : rack.getModulators()) if (m->id == id) return m->connected ? m->out.load() : 0.0f; return 0;
}
void Ui::startSourceDrag (Component& from, int id)
{
    if (auto* c = DragAndDropContainer::findParentDragContainerFor (&from)) { Image im (Image::ARGB, 48, 48, true); { Graphics g (im); g.setColour (col::source (rack, id)); g.fillEllipse (12, 12, 24, 24); g.setColour (col::line); g.drawEllipse (18, 18, 12, 12, 3); } c->startDragging ("src:" + String (id), &from, ScaledImage (im, 2.0)); }
}
void RafLook::applyTheme()
{
    setColour (ResizableWindow::backgroundColourId, col::bg); setColour (PopupMenu::backgroundColourId, col::panel); setColour (PopupMenu::textColourId, col::text); setColour (PopupMenu::highlightedBackgroundColourId, col::cardHi); setColour (PopupMenu::headerTextColourId, col::dim);
    setColour (TextButton::buttonColourId, col::card); setColour (TextButton::textColourOffId, col::text); setColour (TextButton::textColourOnId, col::macro);
    setColour (TextEditor::backgroundColourId, col::line); setColour (TextEditor::textColourId, col::text); setColour (TextEditor::outlineColourId, col::track); setColour (TextEditor::focusedOutlineColourId, col::macro); setColour (TextEditor::highlightColourId, col::macro.withAlpha (0.35f)); setColour (CaretComponent::caretColourId, col::macro);
    setColour (ListBox::backgroundColourId, col::panel); setColour (Label::textColourId, col::text); setColour (Label::textWhenEditingColourId, col::text); setColour (TooltipWindow::backgroundColourId, col::line); setColour (TooltipWindow::textColourId, col::text); setColour (TooltipWindow::outlineColourId, col::track);
    setColour (AlertWindow::backgroundColourId, col::panel); setColour (AlertWindow::textColourId, col::text); setColour (AlertWindow::outlineColourId, col::track);
}

static float luminance (Colour c) { auto f = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); }; return 0.2126f * f (c.getFloatRed()) + 0.7152f * f (c.getFloatGreen()) + 0.0722f * f (c.getFloatBlue()); }
float col::contrast (Colour a, Colour b) { const float x = luminance (a), y = luminance (b); return (jmax (x, y) + 0.05f) / (jmin (x, y) + 0.05f); }
Colour col::ink (Colour c) { const Colour dark (0xff101114); return contrast (dark, c) >= contrast (Colours::white, c) ? dark : Colours::white; }

void RafLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    if (b.getProperties().contains ("solid")) { const auto k = b.findColour (TextButton::buttonColourId); g.setColour (over || down ? k.interpolatedWith (col::ink (k).contrasting(), 0.15f) : k); g.fillRoundedRectangle (b.getLocalBounds().toFloat().reduced (0.5f), 4); return; }      // warning: flat background, text readable in every theme
    const auto c = b.findColour (TextButton::buttonColourId); const auto r = b.getLocalBounds().toFloat().reduced (0.5f); const bool on = b.getToggleState(); col::surface (g, r, 4, down ? col::track : on ? c.interpolatedWith (col::macro, 0.2f) : over ? col::cardHi : c); if (on) { g.setColour (col::macro.withAlpha (0.6f)); g.drawRoundedRectangle (r.reduced (0.5f), 4, 1); }
}

void RafLook::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vert, int pos, int size, bool over, bool down)
{
    g.setColour ((over || down) ? col::dim : col::track); auto r = vert ? Rectangle<int> (x, pos, w, size) : Rectangle<int> (pos, y, size, h); g.fillRoundedRectangle (r.toFloat().reduced (2.0f), 2.0f);
}

void Ui::error (const String& title, const String& msg)
{
    AlertWindow::showAsync (MessageBoxOptions().withIconType (MessageBoxIconType::WarningIcon).withTitle (title).withMessage (msg).withButton ("OK", 1).withAssociatedComponent (root), nullptr);
}

std::unique_ptr<HostProvidedContextMenu> Ui::hostMenu (const AudioProcessorParameter* p) const
{
    auto* e = dynamic_cast<AudioProcessorEditor*> (root); auto* c = e != nullptr && p != nullptr ? e->getHostContext() : nullptr; return c != nullptr ? c->getContextMenuForParameter (p) : nullptr;
}

//============================================================================== ParamControl
ParamControl::ParamControl (Ui& u, Node::Ptr n, Param::Ptr p) : node (std::move (n)), param (std::move (p)), ui (u) { ui.tickers.add (this); setRepaintsOnMouseActivity (false); }
ParamControl::~ParamControl() { ui.tickers.remove (this); }

std::vector<Connection*> ParamControl::connections() const
{
    std::vector<Connection*> r; for (auto* c : ui.rack.getConnections()) if (c->target == node->id && c->param == param->def.id) r.push_back (c); return r;
}

void ParamControl::tick()
{
    const float b = param->base.load(); int n = 0; float mod = 0; for (auto* c : ui.rack.getConnections()) if (c->target == node->id && c->param == param->def.id) mod += ui.rack.modulation (*c, param->def) * (float) ++n;
    const float l = n > 0 ? param->live.load() : b;
    if (wheelIdle > 0 && (wheelIdle -= 1) <= 0) ui.rack.commit();
    if (editor) { if (isShowing()) placeEditor(); else editor.reset(); }      // if the lane scrolls the box moves with the knob
    const String text = valueRow && param->def.showValue ? param->def.text (l) : String();
    if (text != shownText || altOn() != shownAlt || std::abs (b - shownBase) > 0.0005f || std::abs (l - shownLive) > 0.002f || std::abs (mod - shownMod) > 0.003f || n != shownConns || param->hostSlot != shownSlot || ui.assign != shownAssign) { shownSlot = param->hostSlot; shownAlt = altOn(); shownText = text; shownBase = b; shownLive = l; shownMod = mod; shownConns = n; shownAssign = ui.assign; repaint(); }
}

Rectangle<float> ParamControl::dotArea (int i) const { return { (float) getWidth() - 10.0f, 1.0f + 10.0f * (float) i, 9.0f, 9.0f }; }

// Matte body, 1 px highlight at the top, glowing value arc. The outer arcs show the modulation range in the source's colour: they start where the knob stands, the arrow head shows
// where it goes when the source is at its highest (clockwise: plus, the other way: minus); the dot on it is the current place. More than two connections are laid end to end in one arc, because modulations add up
void ParamControl::paintKnob (Graphics& g, Rectangle<float> body, const std::vector<Connection*>& conns, float b, float live)
{
    const auto& d = param->def; const float dia = jmin (body.getWidth() - 12, body.getHeight() - 4), R = dia * 0.5f - (conns.size() == 2 ? 4.2f : 2.0f) /* room for the second arc */, in = R - 4.2f, a0 = MathConstants<float>::pi * 1.25f, span = MathConstants<float>::pi * 1.5f; const auto c = body.getCentre().translated (0, 1.5f); if (in < 3) return;
    auto ang = [=] (float v) { return a0 + span * jlimit (0.0f, 1.0f, v); }; auto arc = [&] (float from, float to, float rad) { Path p; p.addCentredArc (c.x, c.y, rad, rad, 0, ang (from), ang (to), true); return p; };
    const bool hot = hover || drag == value; const int links = (int) conns.size(), rings = links > 2 ? 1 : links; Key key; key << b << (hot ? 1 : 0) << accent << links; for (auto* cn : conns) key << cn->amount.load() << symmetric (*cn) << col::source (ui.rack, cn->source);
    auto ring = [R] (int i) { return R + 3.1f + 2.6f * (float) i; }; auto spot = [&] (float v, float rad) { const float a = ang (v); return Point<float> (c.x + std::sin (a) * rad, c.y - std::cos (a) * rad); };

    knob.draw (g, body.toNearestInt(), key, [&] (Graphics& q)
    {
        q.addTransform (AffineTransform::translation (-(float) body.toNearestInt().getX(), -(float) body.toNearestInt().getY())); auto line = [&] (const Path& p, float w, Colour k) { q.setColour (k); q.strokePath (p, PathStrokeType (w, PathStrokeType::curved, PathStrokeType::rounded)); };
        line (arc (0, 1, R), 2.4f, col::track); const bool bipolar = d.min < 0 && d.max > 0 && approximatelyEqual (d.max, -d.min) && ! d.textFn; const float from = bipolar ? jmin (0.5f, b) : 0, to = bipolar ? jmax (0.5f, b) : b;
        if (to - from > 0.002f) col::glow (q, arc (from, to, R), accent, 2.4f, hot ? 1.5f : 0.9f);
        const Colour k = hot ? col::cardHi.brighter (0.12f) : col::cardHi; q.setColour (Colours::black.withAlpha (0.3f)); q.fillEllipse (c.x - in - 0.5f, c.y - in + 1.2f, 2 * in + 1, 2 * in + 1);
        q.setGradientFill (ColourGradient (k.brighter (0.2f), c.x - in * 0.3f, c.y - in * 0.65f, k.darker (0.42f), c.x + in * 0.45f, c.y + in * 1.1f, true)); q.fillEllipse (c.x - in, c.y - in, 2 * in, 2 * in);
        { Path rim; rim.addCentredArc (c.x, c.y, in - 0.5f, in - 0.5f, 0, -1.15f, 1.15f, true); q.setColour (Colours::white.withAlpha (hot ? 0.42f : 0.28f)); q.strokePath (rim, PathStrokeType (1.0f)); }
        const float an = ang (b), sx = std::sin (an), sy = -std::cos (an); q.setColour (col::text); q.drawLine (c.x + sx * in * 0.42f, c.y + sy * in * 0.42f, c.x + sx * (in - 1.6f), c.y + sy * (in - 1.6f), 1.9f);
        auto head = [&] (float v, float dir, float rad, Colour kc) { const float a = ang (v); const Point<float> at = spot (v, rad), t (std::cos (a) * dir, std::sin (a) * dir), nm (std::sin (a), -std::cos (a)); Path tip; tip.addTriangle (at + t * 4.2f, at + nm * 2.5f - t * 0.6f, at - nm * 2.5f - t * 0.6f); q.setColour (kc); q.fillPath (tip); };
        float up = b, down = b; for (int i = 0; i < links; ++i)
        {
            auto& cn = *conns[(size_t) i]; const float am = cn.amount, dir = am < 0 ? -1.0f : 1.0f; const bool sym = symmetric (cn) != 0; const auto kc = col::source (ui.rack, cn.source); const float rad = ring (rings == 1 ? 0 : i); if (std::abs (am) < 0.004f) continue; float lo = b, hi = b;
            if (links > 2) { if (am > 0 || sym) { const float to2 = up + std::abs (am); line (arc (up, to2, rad), 2.2f, kc.withAlpha (0.6f)); up = to2; } if (am < 0 || sym) { const float to2 = down - std::abs (am); line (arc (to2, down, rad), 2.2f, kc.withAlpha (0.6f)); down = to2; } continue; }
            lo = sym || am < 0 ? b - std::abs (am) : b; hi = sym || am > 0 ? b + std::abs (am) : b; line (arc (lo, hi, rad), 1.8f, kc.withAlpha (0.42f)); head (jlimit (0.0f, 1.0f, b + am), dir, rad, kc.withAlpha (0.9f));
        }
        if (links > 2) { if (up > b + 0.004f) head (jmin (1.0f, up), 1, ring (0), col::text.withAlpha (0.8f)); if (down < b - 0.004f) head (jmax (0.0f, down), -1, ring (0), col::text.withAlpha (0.8f)); }
    });

    // Moving part: each modulator's current contribution and the resulting point
    auto moving = [&] (float x, float rad, Colour k) { x = jlimit (0.0f, 1.0f, x); if (std::abs (x - b) > 0.004f) { g.setColour (k); g.strokePath (arc (jmin (b, x), jmax (b, x), rad), PathStrokeType (2.0f)); } const auto at = spot (x, rad); g.setColour (col::line); g.fillEllipse (at.x - 3.0f, at.y - 3.0f, 6.0f, 6.0f); g.setColour (k.brighter (0.25f)); g.fillEllipse (at.x - 2.4f, at.y - 2.4f, 4.8f, 4.8f); };
    if (links > 2) { float x = b; for (auto* cn : conns) x += ui.rack.modulation (*cn, d); moving (x, ring (0), col::text); } else for (int i = 0; i < links; ++i) moving (b + ui.rack.modulation (*conns[(size_t) i], d), ring (i), col::source (ui.rack, conns[(size_t) i]->source));
    if (! conns.empty()) { const float al = ang (live); g.setColour (col::text); g.fillEllipse (c.x + std::sin (al) * R - 2.3f, c.y - std::cos (al) * R - 2.3f, 4.6f, 4.6f); }
}
int ParamControl::symmetric (const Connection& c) const { auto* m = ui.rack.findNode (c.source); if (m == nullptr) return 0; if (m->type == "lfo") return m->find ("uni")->base < 0.5f ? 1 : 0; auto* bi = m->find ("bi"); return bi != nullptr && bi->base >= 0.5f ? 1 : 0; }
void ParamControl::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat(); const auto conns = connections(); const bool assigning = ui.assign >= 0 && modulatable(); const float b = param->base.load(), live = conns.empty() ? b : param->live.load(); const auto& d = param->def;
    if (dropHover || (assigning && hover)) { g.setColour ((dropHover ? col::text : col::source (ui.rack, ui.assign)).withAlpha (0.16f)); g.fillRoundedRectangle (r.reduced (1), 5); }
    const auto valueArea = valueRow ? r.removeFromBottom (13) : Rectangle<float>(); if (valueRow && d.showValue) { g.setColour (accent.brighter (0.3f)); g.setFont (monoFont (10.5f)); g.drawFittedText (d.text (live), valueArea.toNearestInt(), Justification::centredTop, 1, 0.8f); }
    const auto label = showName ? r.removeFromBottom (13) : Rectangle<float>(); const auto body = r;

    if (d.scale == Scale::choice)
    {
        const auto box = body.withSizeKeepingCentre (jmin (110.0f, body.getWidth() - 6), 20); g.setColour (hover ? col::cardHi : col::line); g.fillRoundedRectangle (box, 4); g.setColour (Colours::white.withAlpha (0.05f)); g.drawRoundedRectangle (box.reduced (0.5f), 4, 1); g.setColour (col::text); g.setFont (monoFont (10.5f)); g.drawFittedText (altOn() ? d.altNames[altOn() - 1].upToFirstOccurrenceOf (" ", false, false) : d.text (live), box.toNearestInt().reduced (3, 0), Justification::centred, 1, 0.7f);
    }
    else if (d.scale == Scale::toggle)
    {
        const auto box = body.withSizeKeepingCentre (28, 15); const bool on = live >= 0.5f; if (on) { g.setColour (accent.withAlpha (0.18f)); g.fillRoundedRectangle (box.expanded (3), 10.5f); } g.setColour (on ? accent.withAlpha (0.9f) : col::line); g.fillRoundedRectangle (box, 7.5f); g.setColour (on ? col::line : col::dim); g.fillEllipse (on ? box.getRight() - 13 : box.getX() + 2, box.getY() + 2, 11, 11);
    }
    else paintKnob (g, body, conns, b, live);

    for (int i = 0; i < jmin (4, (int) conns.size()); ++i) { auto a = dotArea (i).reduced (1); g.setColour (col::line); g.fillEllipse (a.expanded (1)); g.setColour (col::source (ui.rack, conns[(size_t) i]->source)); g.fillEllipse (a); }
    if (const int slot = param->hostSlot; slot >= 0) { g.setColour (accent.brighter (0.2f)); g.setFont (monoFont (9.0f)); g.drawText ("H" + String (slot + 1), 2, 0, 20, 10, Justification::centredLeft, false); }
    if (! showName && drag == none) return;

    // Label below: a pale name at rest, the live value on hover or drag
    String t = (d.brief.isNotEmpty() ? d.brief : d.name).toUpperCase(); bool val = false;
    if (drag == amount && dragConn) { t = percentText (roundToInt (dragConn->amount * 100)); val = true; }
    else if (assigning) { if (auto c = ui.rack.findConnection (ui.assign, node->id, d.id)) { t = percentText (roundToInt (c->amount * 100)); val = true; } }
    else if ((hover || drag == value) && d.scale != Scale::choice && ! (valueRow && d.showValue)) { t = d.text (drag == value ? b : live); val = true; }
    g.setColour (val ? col::text : col::dim.withAlpha (0.85f)); g.setFont (val ? monoFont (10.5f) : monoFont (9.0f).withExtraKerningFactor (0.03f)); g.drawFittedText (t, label.reduced (1.5f, 0).toNearestInt(), Justification::centred, 1, 0.55f);
}
void ParamControl::mouseDown (const MouseEvent& e)
{
    if (editor) editor.reset(); drag = none; lastY = e.position.y; acc = 0; const auto conns = connections();
    if (e.mods.isPopupMenu()) { showMenu(); return; }
    for (int i = 0; i < jmin (4, (int) conns.size()); ++i) if (dotArea (i).contains (e.position)) { drag = amount; dragConn = conns[(size_t) i]; startVal = dragConn->amount; return; }
    if (ui.assign >= 0 && modulatable()) { dragConn = ui.rack.connect (ui.assign, node->id, param->def.id, [&] { auto c = ui.rack.findConnection (ui.assign, node->id, param->def.id); return c ? c->amount.load() : 0.0f; }()); if (dragConn) { drag = amount; startVal = dragConn->amount; } return; }
    if (e.mods.isAltDown() && ! param->def.isDiscrete()) { setCommitted (param->defaultNorm()); return; }
    if (param->def.scale == Scale::choice) { showChoices(); return; }
    if (param->def.scale == Scale::toggle) { if (param->onUserToggle) param->onUserToggle(); param->setByUser (param->base >= 0.5f ? 0.0f : 1.0f); ui.rack.commit(); repaint(); return; }
    drag = value; moved = false; startVal = param->base; param->gesture (true); e.source.enableUnboundedMouseMovement (true);
}

void ParamControl::mouseDrag (const MouseEvent& e)
{
    if (drag == none) return; acc += (lastY - e.position.y) * (e.mods.isShiftDown() ? 0.15f : 1.0f) / 170.0f; lastY = e.position.y;
    if (drag == value) { moved = true; param->setBase (param->def.quantise (startVal + acc)); } else if (dragConn) dragConn->amount = jlimit (-1.0f, 1.0f, startVal + acc); repaint();
}

void ParamControl::mouseUp (const MouseEvent& e)
{
    if (drag == value)
    {
        if (moved && ! e.mouseWasDraggedSinceMouseDown()) param->setBase (startVal);      // a trembling hand must not move the value on a click
        param->gesture (false);
    }
    if (drag != none) { drag = none; Connection::Ptr c = dragConn; dragConn = nullptr; if (c && std::abs (c->amount) < 0.004f) ui.rack.disconnect (c.get()); ui.rack.commit(); } repaint();
}

void ParamControl::mouseDoubleClick (const MouseEvent& e)
{
    if (e.mods.isPopupMenu() || e.mods.isAltDown() || param->def.isDiscrete() || ui.assign >= 0) return;
    for (int i = 0; i < jmin (4, (int) connections().size()); ++i) if (dotArea (i).contains (e.position)) return;      // the dot is the amount of the connection
    if (drag == value) param->gesture (false); drag = none; editText();
}

void ParamControl::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    // The wheel scrolls the lane; it changes the value only with Ctrl held
    if (! e.mods.isCtrlDown()) { Component::mouseWheelMove (e, w); return; }
    const int steps = param->def.stepsFn ? param->def.stepsFn() : 0; if (steps > 1) { param->setByUser (param->def.quantise (param->base + (w.deltaY > 0 ? 1.0f : -1.0f) / (float) (steps - 1))); wheelIdle = 15; repaint(); return; }
    const float s = param->def.scale == Scale::choice ? (w.deltaY > 0 ? 1.0f : -1.0f) / jmax (1.0f, param->def.max) : w.deltaY * (e.mods.isShiftDown() ? 0.02f : 0.12f); setAlt (0); param->setByUser (param->base + s); wheelIdle = 15; repaint();
}

int ParamControl::altOn() const { auto* a = alt(); return a != nullptr ? jmin ((int) a->def.toValue (a->base), param->def.altNames.size()) : 0; }
void ParamControl::setAlt (int i) { if (auto* a = alt(); a != nullptr && i != altOn()) { if (a->onUserToggle) a->onUserToggle(); a->setBase (a->def.toNorm ((float) i)); } }
PopupMenu choiceMenu (const ParamDef& d, int cur, std::function<void (int)> pick)
{
    PopupMenu m, sub; String open; bool ticked = false; auto flush = [&] { if (open.isNotEmpty()) m.addSubMenu (open, sub, true, nullptr, ticked); sub.clear(); open = {}; ticked = false; };
    for (int i = 0; i < d.choices.size(); ++i) { const auto g = d.choiceGroups[i]; if (g != open) flush(); open = g; auto& to = g.isEmpty() ? m : sub; to.addItem (i < d.choiceHints.size() ? d.choiceHints[i] : d.choices[i], true, i == cur, [pick, i] { pick (i); }); ticked = ticked || i == cur; } flush(); return m;
}
void ParamControl::showChoices()
{
    Component::SafePointer<ParamControl> self (this); auto m = choiceMenu (param->def, altOn() ? -1 : (int) param->def.toValue (param->base), [self] (int i) { if (self) self->setCommitted (self->param->def.toNorm ((float) i)); });
    if (const auto* gate = node->find ("v27"); alt() != nullptr && (gate == nullptr || gate->base >= 0.5f)) { m.addSeparator(); for (int i = 1; i <= param->def.altNames.size(); ++i) m.addItem (param->def.altNames[i - 1], true, altOn() == i, [self, i] { if (self) { self->setAlt (i); self->ui.rack.commit(); self->repaint(); } }); } m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMinimumWidth (getWidth()));
}

// FL's own menu. An unbound effect/modulator knob is first bound to a free Host Param. A short wait lets Raf's menu close completely and FL see the new name
void ParamControl::openHostMenu (bool assignFirst)
{
    if (assignFirst && param->hostSlot < 0) { if (ui.rack.assignHostSlot (node->id, param->def.id) < 0) return; ui.rack.commit(); }
    auto* hp = ui.proc.hostParameterFor (*param); if (hp == nullptr) return; RafProcessor::touch (*hp);
    Timer::callAfterDelay (60, [self = Component::SafePointer<ParamControl> (this), hp] { if (! self || ! self->isShowing()) return; if (auto m = self->ui.hostMenu (hp)) m->showNativeMenu (self->ui.root->getLocalArea (self.getComponent(), self->getLocalBounds()).getCentre()); });
}
void ParamControl::addHostItems (PopupMenu& m)
{
    Component::SafePointer<ParamControl> self (this); auto* hp = ui.proc.hostParameterFor (*param); const bool dynamic = Rack::isDynamic (node->id); m.addSeparator();
    if (hp == nullptr)
    {
        if (! dynamic) return; const bool room = ui.rack.hasFreeHostSlot();
        m.addItem ("Automate in FL (Host Param)", room, false, [self] { if (self) { const int s = self->ui.rack.assignHostSlot (self->node->id, self->param->def.id); self->ui.rack.commit(); if (auto* q = s >= 0 ? self->ui.proc.hostParameterFor (*self->param) : nullptr) RafProcessor::touch (*q); } });
        if (ui.hostMenu (ui.proc.getParameters()[0]) != nullptr) m.addItem ("Automate and open FL Studio menu...", room, false, [self] { if (self) self->openHostMenu (true); }); return;
    }
    const int slot = param->hostSlot; m.addSectionHeader ("FL Studio: " + hp->getName (64)); bool native = false;
    if (auto h = ui.hostMenu (hp)) { native = true; const auto eq = h->getEquivalentPopupMenu(); for (PopupMenu::MenuItemIterator it (eq); it.next();) m.addItem (PopupMenu::Item (it.getItem())); m.addItem (eq.getNumItems() > 0 ? "More in FL Studio menu..." : "FL Studio menu...", [self] { if (self) self->openHostMenu (false); }); }
    m.addItem (native ? "Set as last tweaked" : "Set as last tweaked (then Tools > Last tweaked in FL)", [hp] { RafProcessor::touch (*hp); });
    if (slot >= 0) m.addItem ("Remove from FL automation (Host Param " + String (slot + 1) + ")", [self, slot] { if (self) { self->ui.rack.clearHostSlot (slot); self->ui.rack.commit(); } });
}

void ParamControl::showMenu() { buildMenu().showMenuAsync (PopupMenu::Options().withTargetComponent (this)); }
PopupMenu ParamControl::buildMenu()
{
    PopupMenu m; Component::SafePointer<ParamControl> self (this); m.addSectionHeader (param->def.name + ": " + param->def.text (param->base));
    auto item = [&] (const String& name, const String& shortcut, std::function<void()> f) { PopupMenu::Item i (name); i.itemID = -1; i.action = std::move (f); if (! param->def.isDiscrete()) i.shortcutKeyDescription = shortcut; m.addItem (std::move (i)); };
    item ("Enter value...", "Double-click", [self] { if (self) self->editText(); }); item ("Reset to default", "Alt+Click", [self] { if (self) self->setCommitted (self->param->defaultNorm()); });
    addHostItems (m);
    if (extendMenu) extendMenu (m);
    if (modulatable())
    {
        PopupMenu add; for (int i = 0; i < kNumMacros; ++i) { const int id = Rack::macroSourceId (i); add.addItem (ui.rack.sourceName (id), [self, id] { if (self) { self->ui.rack.connect (id, self->node->id, self->param->def.id, 0.3f); self->ui.rack.commit(); } }); }
        if (! ui.rack.getModulators().isEmpty()) add.addSeparator(); for (auto* x : ui.rack.getModulators()) { const int id = x->id; add.addItem (ui.rack.sourceName (id), [self, id] { if (self) { self->ui.rack.link (id, *self->node, *self->param); self->ui.rack.commit(); } }); }
        m.addSeparator(); m.addSubMenu ("Add modulation", add);
        for (auto* c : connections())
        {
            Connection::Ptr cp (c); PopupMenu s; for (int a : { 100, 75, 50, 25, 10, -10, -25, -50, -75, -100 }) s.addItem (percentText (a), [self, cp, a] { if (self) { cp->amount = (float) a / 100.0f; self->ui.rack.commit(); } });
            s.addSeparator(); s.addItem ("Remove", [self, cp] { if (self) { self->ui.rack.disconnect (cp.get()); self->ui.rack.commit(); } }); m.addSubMenu (ui.rack.sourceName (c->source) + "  " + percentText (roundToInt (c->amount * 100)), s);
        }
    }
    return m;
}

void ParamControl::editText()
{
    if (param->def.isDiscrete()) { showChoices(); return; }

    const String before = param->def.text (param->base);
    editor = std::make_unique<ValueBox> (ui.keys, before);
    editor->isValid = [p = param] (const String& s) { return p->def.read (s).has_value(); };
    editor->onClose = [this, before, box = editor.get()] (bool accepted)
    {
        const auto typed = box->getText();
        if (accepted && typed != before)                                  // same text: rounded text must not shift the value
            if (const auto n = param->def.read (typed)) setCommitted (*n);      // unreadable: the old value stays
        MessageManager::callAsync ([self = Component::SafePointer<ParamControl> (this), box] { if (self && self->editor.get() == box) self->editor.reset(); });
    };
    (ui.root != nullptr ? ui.root : this)->addAndMakeVisible (*editor); placeEditor(); editor->open();
}
// The box may be wider than the knob; so it sits at the top of the window and does not spill over the edges
void ParamControl::placeEditor()
{
    auto* host = editor->getParentComponent(); if (host == nullptr) return;
    const int body = getHeight() - (showName ? 13 : 0) - (valueRow ? 13 : 0), w = jlimit (74, 150, roundToInt (GlyphArrangement::getStringWidth (monoFont (12.0f), param->def.text (param->base))) + 18);
    editor->setBounds (Rectangle<int> (w, 22).withCentre (host->getLocalPoint (this, Point<int> (getWidth() / 2, body / 2))).constrainedWithin (host->getLocalBounds()));
}

bool ParamControl::isInterestedInDragSource (const SourceDetails& d) { return modulatable() && d.description.toString().startsWith ("src:"); }
void ParamControl::itemDropped (const SourceDetails& d) { dropHover = false; const int id = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue(); if (! ui.rack.findConnection (id, node->id, param->def.id)) ui.rack.link (id, *node, *param); ui.rack.commit(); repaint(); }

//============================================================================== SourceHandle
SourceHandle::SourceHandle (Ui& u, int s) : ui (u), id (s) { setTooltip ("Drag onto a knob to connect.  Click: assign mode, then drag knobs to set the amount."); setMouseCursor (MouseCursor::DraggingHandCursor); }
void SourceHandle::paint (Graphics& g)
{
    const auto c = col::source (ui.rack, id); auto r = getLocalBounds().toFloat().withSizeKeepingCentre (16, 16); const bool on = ui.assign == id; g.setColour (on ? c : c.withAlpha (isMouseOver() ? 0.45f : 0.22f)); g.fillEllipse (r); g.setColour (on ? col::line : c); const auto m = r.getCentre();
    Path p; for (int i = 0; i < 4; ++i) { Path t; t.addTriangle (-2.2f, -3.4f, 2.2f, -3.4f, 0, -6.2f); p.addPath (t, AffineTransform::rotation ((float) i * MathConstants<float>::halfPi).translated (m)); } g.fillPath (p); g.fillEllipse (m.x - 1.5f, m.y - 1.5f, 3, 3);
}
void SourceHandle::mouseDrag (const MouseEvent& e)
{
    if (dragged || e.getDistanceFromDragStart() < 4) return; dragged = true; ui.startSourceDrag (*this, id);
}
void SourceHandle::mouseUp (const MouseEvent&) { if (! dragged) ui.setAssign (id); dragged = false; }

//============================================================================== IconButton
void paintLiveTag (Graphics& g, Rectangle<float> r)
{
    r = r.withSizeKeepingCentre ((float) liveTagW, (float) liveTagH); g.setColour (col::macro); g.fillRoundedRectangle (r, 3); g.setColour (col::ink (col::macro)); g.setFont (uiFont (9.5f, true)); g.drawText ("LIVE", r, Justification::centred, false);
}

void IconButton::paintButton (Graphics& g, bool over, bool)
{
    const bool on = getToggleState(); auto r = getLocalBounds().toFloat(); const auto c = r.getCentre(); Colour cl = ! isEnabled() ? col::track : on ? onColour : over ? col::text : col::dim; g.setColour (cl); Path p; const PathStrokeType st (1.7f, PathStrokeType::curved, PathStrokeType::rounded);
    switch (kind)
    {
        case power: p.addCentredArc (c.x, c.y + 0.5f, 4.8f, 4.8f, 0, 0.75f, MathConstants<float>::twoPi - 0.75f, true); p.startNewSubPath (c.x, c.y - 5.5f); p.lineTo (c.x, c.y - 0.5f); g.strokePath (p, st); break;
        case close: p.startNewSubPath (c.x - 3.5f, c.y - 3.5f); p.lineTo (c.x + 3.5f, c.y + 3.5f); p.startNewSubPath (c.x + 3.5f, c.y - 3.5f); p.lineTo (c.x - 3.5f, c.y + 3.5f); g.strokePath (p, st); break;
        case link: p.startNewSubPath (c.x - 3, c.y - 5); p.lineTo (c.x - 3, c.y + 5); p.startNewSubPath (c.x + 3, c.y - 5); p.lineTo (c.x + 3, c.y + 5); g.strokePath (p, PathStrokeType (2.4f)); break;
        case prev: case next: { const float s = kind == prev ? -1.0f : 1.0f; p.startNewSubPath (c.x - 2 * s, c.y - 4.5f); p.lineTo (c.x + 2.5f * s, c.y); p.lineTo (c.x - 2 * s, c.y + 4.5f); g.strokePath (p, st); break; }
        case undo: case redo: { p.startNewSubPath (-5, -1.5f); p.lineTo (2, -1.5f); p.addCentredArc (2, 1.5f, 3, 3, 0, 0, MathConstants<float>::pi, false); p.lineTo (-1, 4.5f); p.startNewSubPath (-2, -4.5f); p.lineTo (-5, -1.5f); p.lineTo (-2, 1.5f); g.strokePath (p, st, AffineTransform::scale (kind == undo ? 1.0f : -1.0f, 1).translated (c)); break; }
        case expand: for (float s : { -1.0f, 1.0f }) { p.startNewSubPath (c.x + 1.2f * s, c.y - 1.2f * s); p.lineTo (c.x + 4.5f * s, c.y - 4.5f * s); p.startNewSubPath (c.x + 1.2f * s, c.y - 4.5f * s); p.lineTo (c.x + 4.5f * s, c.y - 4.5f * s); p.lineTo (c.x + 4.5f * s, c.y - 1.2f * s); } g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded)); break;
        case delta: if (on) { g.fillRoundedRectangle (r.withSizeKeepingCentre (jmin (18.0f, r.getWidth()), 16), 3); g.setColour (col::ink (cl)); } p.addTriangle (c.x, c.y - 4.5f, c.x + 5, c.y + 4, c.x - 5, c.y + 4); g.strokePath (p, PathStrokeType (1.7f, PathStrokeType::mitered)); break;
        case scope: for (int i = 0; i <= 16; ++i) { const float x = (float) i / 16, y = c.y - 4.5f * std::sin (x * MathConstants<float>::twoPi); if (i == 0) p.startNewSubPath (c.x - 7, y); else p.lineTo (c.x - 7 + 14 * x, y); } g.strokePath (p, st); break;
        case pad: { const auto box = r.withSizeKeepingCentre (13, 11); g.drawRoundedRectangle (box, 1.5f, 1.3f); g.fillEllipse (box.getX() + 7, box.getY() + 2, 3.5f, 3.5f); g.setOpacity (0.5f); g.fillRect (box.getX() + 1, box.getY() + 3.3f, 11.0f, 1.0f); g.fillRect (box.getX() + 8.3f, box.getY() + 1, 1.0f, 9.0f); break; }
        case dynamic: for (float s : { -1.0f, 1.0f }) { p.startNewSubPath (c.x - 3, c.y + 2.6f * s); p.lineTo (c.x, c.y + 5.6f * s); p.lineTo (c.x + 3, c.y + 2.6f * s); } p.startNewSubPath (c.x - 4.5f, c.y); p.lineTo (c.x + 4.5f, c.y); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded)); break;
        case mute: case solo: if (on) { g.fillRoundedRectangle (r.withSizeKeepingCentre (17, 15), 3); g.setColour (col::ink (cl)); } g.setFont (uiFont (11.5f, true)); g.drawText (kind == mute ? "M" : "S", getLocalBounds(), Justification::centred); break;
    }
}

//============================================================================== EffectBrowser
EffectBrowser::EffectBrowser (std::function<void (const Item&)> p, std::function<void()> f) : onPick (std::move (p)), onFile (std::move (f))
{
    addAndMakeVisible (search); addAndMakeVisible (list); addAndMakeVisible (file); addAndMakeVisible (refresh); search.setFont (uiFont (14)); search.setTextToShowWhenEmpty ("Search effects, plugins or vendors", col::dim); search.onTextChange = [this] { filter(); };
    search.onReturnKey = [this] { for (int i = 0; i < (int) shown.size(); ++i) if (! shown[(size_t) i].header) { pick (i); return; } }; search.onEscapeKey = [this] { if (auto* c = findParentComponentOfClass<CallOutBox>()) c->dismiss(); };
    list.setModel (this); list.addMouseListener (this, true); list.setRowHeight (24); file.setButtonText ("Choose VST3 file..."); refresh.setButtonText ("Rescan"); file.onClick = [this] { auto cb = onFile; if (auto* c = findParentComponentOfClass<CallOutBox>()) c->dismiss(); if (cb) cb(); };
    refresh.onClick = [this] { SharedResourcePointer<PluginHost>()->refresh(); build(); filter(); }; build(); filter(); setSize (300, 460);
}
void EffectBrowser::parentHierarchyChanged() { if (isShowing()) search.grabKeyboardFocus(); }
void EffectBrowser::build()
{
    all.clear(); String cat; for (auto& i : getModuleRegistry()) { if (i.category != cat) { cat = i.category; all.push_back ({ true, cat, {}, {}, col::category (cat), false }); } all.push_back ({ false, i.name, i.type, {}, col::category (cat), false }); }
    SharedResourcePointer<PluginHost> host; String ven = "\n"; for (auto& e : host->entries()) { if (e.vendor != ven) { ven = e.vendor; all.push_back ({ true, "VST3  " + (ven.isEmpty() ? String ("Other") : ven), {}, {}, col::dim, false }); } all.push_back ({ false, e.name, "vst3", e.path, col::category ("VST3"), host->isBlocked (e.path) }); }
}
void EffectBrowser::filter()
{
    shown.clear(); const auto words = StringArray::fromTokens (search.getText().toLowerCase(), " ", ""); const Item* head = nullptr; bool pushed = false;
    for (auto& i : all) { if (i.header) { head = &i; pushed = false; continue; } const auto hay = (i.text + " " + (head ? head->text : String())).toLowerCase(); bool ok = true; for (auto& w : words) ok = ok && hay.contains (w); if (! ok) continue; if (! pushed && head) { shown.push_back (*head); pushed = true; } shown.push_back (i); }
    list.updateContent(); list.repaint(); if (! shown.empty()) list.scrollToEnsureRowIsOnscreen (0); track();
}
void EffectBrowser::point (const MouseEvent& e) { mouseAt = e.getEventRelativeTo (&list).getPosition(); track(); }
void EffectBrowser::track()
{
    const int row = list.getLocalBounds().contains (mouseAt) && mouseAt.x < list.getVisibleContentWidth() ? list.getRowContainingPosition (mouseAt.x, mouseAt.y) : -1;
    if (row != hot) { const int old = std::exchange (hot, row); list.repaintRow (old); list.repaintRow (hot); }
}
void EffectBrowser::pick (int row) { if (! isPositiveAndBelow (row, (int) shown.size()) || shown[(size_t) row].header) return; const Item it = shown[(size_t) row]; auto cb = onPick; if (auto* c = findParentComponentOfClass<CallOutBox>()) c->dismiss(); MessageManager::callAsync ([cb, it] { cb (it); }); }
void EffectBrowser::paintListBoxItem (int row, Graphics& g, int w, int h, bool)
{
    if (! isPositiveAndBelow (row, (int) shown.size())) return; auto& i = shown[(size_t) row]; const bool over = ! i.header && row == hot;
    if (i.header) { g.setColour (i.colour); g.setFont (uiFont (12, true)); g.drawText (i.text, 8, 3, w - 12, h - 3, Justification::centredLeft); return; }
    if (over) { g.setColour (col::cardHi); g.fillRoundedRectangle (4, 1, (float) w - 8, (float) h - 2, 4); } g.setColour (i.blocked ? col::warn : col::text); g.setFont (uiFont (14)); g.drawText (i.blocked ? i.text + "  (crashed last time)" : i.text, 18, 0, w - 24, h, Justification::centredLeft);
}
void EffectBrowser::paint (Graphics& g) { g.fillAll (col::panel); }
void EffectBrowser::resized() { auto r = getLocalBounds().reduced (6); search.setBounds (r.removeFromTop (28)); r.removeFromTop (6); auto b = r.removeFromBottom (26); r.removeFromBottom (6); file.setBounds (b.removeFromLeft (b.getWidth() / 2 - 3)); refresh.setBounds (b.withTrimmedLeft (6)); list.setBounds (r); list.getViewport()->setScrollBarThickness (9); list.getViewport()->setViewPosition (0, 0); }

void Logo::draw (Graphics& g, Rectangle<int> r)
{
    const auto c = col::bg.getPerceivedBrightness() < 0.5f ? Colours::white : Colour (0xff14171c); const float px = (float) r.getWidth() * jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); Key k; k << c;
    im.draw (g, r, k, [&] (Graphics& q) { SharedResourcePointer<Faces> f; auto s = f->logo; while ((float) s.getWidth() >= 2 * px) s = s.rescaled (s.getWidth() / 2, s.getHeight() / 2, Graphics::highResamplingQuality); q.setImageResamplingQuality (Graphics::highResamplingQuality); q.setColour (c); q.drawImage (s, r.withZeroOrigin().toFloat(), RectanglePlacement::centred, true); });
}