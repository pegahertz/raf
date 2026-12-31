#include "UiRack.h"
#include "PitchTracker.h"

using namespace juce;

static int hashOf (const Node& n) { int h = 17; for (auto* p : n.params) h = h * 31 + (paramShown (n, *p) ? 1 : 0); return h; }

//============================================================================== ModuleCard
ModuleCard::ModuleCard (Ui& u, Module::Ptr m) : module (std::move (m)), ui (u), hosted (dynamic_cast<HostedModule*> (module.get())), colour (col::category (getModuleCategory (module->type)))
{
    addAndMakeVisible (power); addAndMakeVisible (close); power.onColour = activeTheme.ledForModules ? col::led : colour; power.onClick = [this] { module->bypass = ! module->bypass; ui.rack.commit(); };
    addAndMakeVisible (delta); delta.onClick = [this] { module->delta = ! module->delta; };
    close.onClick = [this] { const int id = module->id; auto& r = ui.rack; MessageManager::callAsync ([&r, id, s = Component::SafePointer<ModuleCard> (this)] { if (s) { r.removeModule (id); r.commit(); } }); };
    if (hosted != nullptr)
    {
        for (auto* b : { &open, &embed, &learn }) b->setColour (TextButton::buttonColourId, col::cardHi);
        addAndMakeVisible (open); open.setButtonText (hosted->inst ? "UI" : String ("Retry")); open.setTooltip ("Open / close the plugin window");
        open.onClick = [this] { if (hosted->inst) { if (hosted->isWindowOpen()) hosted->closeWindow(); else hosted->showWindow (ui.root); } else { const int id = module->id; auto& r = ui.rack; MessageManager::callAsync ([&r, id, s = Component::SafePointer<ModuleCard> (this)] { if (s) r.retryHosted (id); }); } };
        if (hosted->inst)
        {
            addAndMakeVisible (embed); embed.setButtonText ("Embed"); embed.setTooltip ("Show the plugin inside Raf"); embed.onClick = [this] { if (ui.embed) ui.embed (hosted); };
            addAndMakeVisible (learn); learn.setButtonText ("Learn"); learn.setTooltip ("Click, then move a control in the plugin: it is added to the card and exposed to FL. Full list: right-click the header.");
            learn.onClick = [this] { const int lt = hosted->lastTouched; if (lt >= 0 && ! hosted->params[lt]->exposed) { pin (lt); return; } hosted->lastTouched = -1; hosted->learning = ! hosted->learning; };
        }
    }
    if ((view = createModuleView (ui, module.get()))) addAndMakeVisible (*view);
    rebuildParams(); ui.tickers.add (this);
}
ModuleCard::~ModuleCard() { ui.tickers.remove (this); }

int ModuleCard::visibleHash() const { return hashOf (*module); }
void ModuleCard::pin (int i)
{
    hosted->learning = false; hosted->lastTouched = -1; if (! isPositiveAndBelow (i, hosted->mixIndex)) return; hosted->params[i]->exposed = true;
    ui.rack.assignHostSlot (hosted->id, hosted->params[i]->def.id); ui.rack.commit();
}
PopupMenu ModuleCard::paramList()
{
    PopupMenu menu, sub; int count = 0; String first; Component::SafePointer<ModuleCard> self (this);
    for (int i = 0; i < hosted->mixIndex && i < 2000; ++i) { auto* p = hosted->params.getObjectPointerUnchecked (i); if (p->def.name.isEmpty() || p->def.name.startsWithIgnoreCase ("MIDI CC")) continue; if (count % 30 == 0) first = p->def.name; sub.addItem (p->def.name, true, p->exposed, [self, i] { if (self) { auto& e = self->hosted->params[i]->exposed; e = ! e; self->ui.rack.commit(); } }); if (++count % 30 == 0) { menu.addSubMenu (first + " ... " + p->def.name, sub); sub.clear(); } }
    if (sub.getNumItems() > 0) { if (count <= 30) return sub; menu.addSubMenu (first + " ...", sub); } return menu;
}
void ModuleCard::rebuildParams()
{
    hash = visibleHash(); controls.clear();
    Array<Param*> order; if (hosted != nullptr && hosted->mixIndex >= 0) order.add (hosted->params[hosted->mixIndex].get()); for (auto* p : module->params) if (paramShown (*module, *p)) order.addIfNotAlreadyThere (p);
    for (auto* p : order)
    {
        auto* c = controls.add (new ParamControl (ui, module.get(), p)); c->accent = colour; addAndMakeVisible (c);
        if (hosted != nullptr && p->def.id != "raf_mix") c->extendMenu = [this, pp = Param::Ptr (p)] (PopupMenu& m) { Component::SafePointer<ModuleCard> self (this); m.addItem ("Hide from card", [self, pp] { if (self) { pp->exposed = false; self->ui.rack.commit(); } }); };
    }
    resized();
}
int ModuleCard::idealHeight (int width) const
{
    if (module->collapsed) return headerH;
    const int n = columns (width - 8), rows = (controls.size() + n - 1) / n; return headerH + (view ? view->height() + 4 : 0) + rows * cellH + 6 + buttonsH();
}
int ModuleCard::idealWidth (int height, int viewW) const
{
    if (module->collapsed) return foldedW; const int rows = rowsIn (height), cols = (controls.size() + rows - 1) / rows; return jmax (hosted != nullptr ? 200 : 118, 8 + (view ? roundToInt ((float) viewW * view->stretch()) + 4 : 0) + cols * 58);
}
void ModuleCard::layoutParent() { if (auto* l = findParentComponentOfClass<LaneView>()) l->resized(); }
void ModuleCard::tick()
{
    if (module->bypass != lastBypass) { lastBypass = module->bypass; repaint(); } power.setToggleState (! module->bypass, dontSendNotification);
    if (module->delta != lastDelta) { lastDelta = module->delta; delta.setToggleState (lastDelta, dontSendNotification); resized(); repaint(); }
    if (module->liveNow() != lastLive) { lastLive = module->liveNow(); repaint(); } const bool idle = module->bypass || (lastLive && module->bypassedInLive());
    if (visibleHash() != hash) { rebuildParams(); layoutParent(); }
    if (hosted != nullptr && hosted->inst) { const int lt = hosted->lastTouched; if (hosted->learning && lt >= 0) pin (lt); const bool on = hosted->learning; learn.setButtonText (on ? "Move..." : lt >= 0 && ! hosted->params[lt]->exposed ? "+ " + hosted->params[lt]->def.name : "Learn"); learn.setColour (TextButton::textColourOffId, on ? col::macro : col::text); }
    if (view && ! module->collapsed && ui.expanded < 0) { view->setAlpha (idle ? 0.45f : 1.0f); view->refresh(); }
    for (auto* c : controls) c->setAlpha (idle ? 0.45f : 1.0f);
}

void ModuleCard::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); const auto c = lastDelta ? col::warn : module->bypass ? col::track : colour; const float tint = lastDelta ? 0.3f : 0.13f; col::surface (g, r, 5, col::card);
    if (lastDelta) col::frame (g, r, 6, 2, col::warn);      // must not stay on by accident
    if (! folded() && hosted == nullptr && g.getClipBounds().getY() >= headerH) return;      // only the body is being refreshed
    if (folded())
    {
        g.setColour (c.withAlpha (tint)); g.fillRoundedRectangle (r, 5); g.setColour (module->bypass ? col::dim : col::text); g.setFont (uiFont (13, true)); if (lastLive) { paintLiveTag (g, { 0, lastDelta ? 50.0f : 28.0f, r.getWidth(), (float) liveTagH }); g.setColour (module->bypass ? col::dim : col::text); g.setFont (uiFont (13, true)); } Graphics::ScopedSaveState ss (g); g.addTransform (AffineTransform::rotation (-MathConstants<float>::halfPi).translated (0, r.getBottom())); g.drawFittedText (module->name, 10, 0, getHeight() - (lastDelta ? 64 : 42) - (lastLive ? 18 : 0), getWidth(), Justification::centredLeft, 1, 0.7f); return;
    }
    g.setColour (c.withAlpha (tint)); g.fillRoundedRectangle (r.withHeight (headerH), 5);
    { Path p; const float x = 11, y = headerH * 0.5f; if (module->collapsed) { p.startNewSubPath (x - 1.5f, y - 3.5f); p.lineTo (x + 2, y); p.lineTo (x - 1.5f, y + 3.5f); } else { p.startNewSubPath (x - 3.5f, y - 1.5f); p.lineTo (x, y + 2); p.lineTo (x + 3.5f, y - 1.5f); } g.setColour (headerOver ? col::text : c); g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded)); }
    g.setColour (module->bypass ? col::dim : col::text); g.setFont (uiFont (13, true)); const int nameEnd = (delta.isVisible() ? delta : power).getX() - (lastLive ? liveTagW + 4 : 0); g.drawFittedText (module->name, 20, 0, nameEnd - 22, headerH, Justification::centredLeft, 1, 0.75f); if (lastLive) paintLiveTag (g, { (float) nameEnd + 1, 0, (float) liveTagW, (float) headerH });
    if (hosted != nullptr && ! hosted->inst && ! module->collapsed) { g.setColour (col::warn); g.setFont (uiFont (11.5f)); g.drawFittedText (hosted->error + ". Settings are kept.", 8, headerH, getWidth() - 16, 30, Justification::centredLeft, 2); }
}
void ModuleCard::resized()
{
    auto r = getLocalBounds(); if (folded()) { for (auto* c : controls) c->setVisible (false); for (auto* b : { &open, &embed, &learn }) b->setVisible (false); if (view) view->setVisible (false); close.setVisible (false); power.setBounds ((getWidth() - 20) / 2, 5, 20, 20); delta.setVisible (lastDelta); delta.setBounds ((getWidth() - 20) / 2, 27, 20, 20); return; }
    auto h = r.removeFromTop (headerH); close.setVisible (! tight()); if (close.isVisible()) close.setBounds (h.removeFromRight (20)); power.setBounds (h.removeFromRight (20)); delta.setVisible (! tight() || lastDelta); if (delta.isVisible()) delta.setBounds (h.removeFromRight (20)); const bool vis = ! module->collapsed, showView = vis;
    for (auto* c : controls) c->setVisible (vis); open.setVisible (vis && hosted); for (auto* b : { &embed, &learn }) b->setVisible (vis && hosted && hosted->inst); if (view) view->setVisible (showView); if (! vis) return;
    const int n = columns (r.getWidth()); r.reduce (4, 0); if (view && ui.compact) { const int rows = rowsIn (getHeight()), cols = (controls.size() + rows - 1) / rows; auto k = r.removeFromRight (jmin (cols * 58, r.getWidth() - 60)); view->setBounds (r.withTrimmedTop (3).withTrimmedBottom (5).withTrimmedRight (4)); r = k; }
    else if (view && showView) { r.removeFromTop (3); view->setBounds (r.removeFromTop (view->height()).reduced (1, 0)); r.removeFromTop (1); }
    if (hosted != nullptr) { if (! hosted->inst) r.removeFromTop (30); auto b = r.removeFromTop (26).withTrimmedTop (2); if (hosted->inst) { b = b.withWidth (jmin (b.getWidth(), 260)); const int bw = b.getWidth() / 3; open.setBounds (b.removeFromLeft (bw - 8)); embed.setBounds (b.removeFromLeft (bw + 4).withTrimmedLeft (3)); learn.setBounds (b.withTrimmedLeft (3)); } else open.setBounds (b); r.removeFromTop (2); }
    if (ui.compact)
    {
        const int rows = rowsIn (getHeight()), cols = jmax (1, (controls.size() + rows - 1) / rows), used = (controls.size() + cols - 1) / cols, ch = jlimit (45, 66, (r.getHeight() - 4) / jmax (1, used)), w = r.getWidth() / cols; r.removeFromTop (jmax (0, (r.getHeight() - used * ch) / 2 - 2));
        for (int i = 0; i < controls.size(); ++i) controls[i]->setBounds (r.getX() + (i % cols) * w, r.getY() + (i / cols) * ch, w, ch); return;
    }
    const int w = r.getWidth() / n, ch = cellH; for (int i = 0; i < controls.size(); ++i) controls[i]->setBounds (r.getX() + (i % n) * w, r.getY() + (i / n) * ch, w, ch);
}
void ModuleCard::toggleCollapsed() { module->collapsed = ! module->collapsed; resized(); layoutParent(); repaint(); ui.rack.commit(); }
void ModuleCard::mouseMove (const MouseEvent& e) { const bool o = onHeader (e.y); if (o != headerOver) { headerOver = o; repaint (0, 0, 20, headerH); } }
void ModuleCard::mouseExit (const MouseEvent&) { if (headerOver) { headerOver = false; repaint (0, 0, 20, headerH); } }
void ModuleCard::mouseDown (const MouseEvent& e) { dragging = false; if (e.mods.isPopupMenu()) showMenu(); }
void ModuleCard::mouseUp (const MouseEvent& e) { if (! dragging && ! e.mods.isPopupMenu() && onHeader (e.getMouseDownY()) && e.mouseWasClicked()) toggleCollapsed(); dragging = false; }
void ModuleCard::mouseDrag (const MouseEvent& e)
{
    if (dragging || e.mods.isPopupMenu() || ! onHeader (e.getMouseDownY()) || e.getDistanceFromDragStart() < 5) return; dragging = true;
    if (auto* c = DragAndDropContainer::findParentDragContainerFor (this)) c->startDragging ("mod:" + String (module->id), this, ScaledImage (createComponentSnapshot (getLocalBounds().withHeight (jmin (90, getHeight())), true, 1.0f).convertedToFormat (Image::ARGB)));
}
PopupMenu ModuleCard::menu()
{
    PopupMenu m; Component::SafePointer<ModuleCard> self (this); m.addSectionHeader (module->name);
    m.addItem ("Bypass", true, module->bypass, [self] { if (self) { self->module->bypass = ! self->module->bypass; self->ui.rack.commit(); } });
    m.addItem ("Delta (hear only the change)", true, module->delta, [self] { if (self) self->module->delta = ! self->module->delta; });
    m.addItem ("Duplicate", [self] { if (! self) return; auto& r = self->ui.rack; int l, p; if (r.findModule (self->module->id, l, p)) { r.duplicateModule (self->module->id, l, p + 1); r.commit(); } });
    m.addItem (module->collapsed ? "Expand" : "Collapse", [self] { if (self) self->toggleCollapsed(); });
    if (hosted != nullptr && hosted->inst) m.addSubMenu ("Knobs on card", paramList()); if (hasModuleEditor (*module)) m.addItem ("Open large editor", [self] { if (self && self->ui.expand) self->ui.expand (self->module.get()); });
    if (module->canHearSide() && ! ui.rack.sideAligned()) m.addItem ("Align sidechain timing (made before v2.2)", [self] { if (self) { self->ui.rack.setSideAligned (true); self->ui.rack.commit(); } });      // opened switched off so that an old project stays the same; disappears once switched on
    if (auto* s = module->type == "multi" ? module->find ("smooth") : nullptr; s != nullptr && s->base < 0.5f) m.addItem ("Smooth crossover sweeps (made before v2.4)", [self, s = Param::Ptr (s)] { if (self) { s->setBase (1); self->ui.rack.commit(); } });
    if (auto* s = module->type == "multi" ? module->find ("linenv") : nullptr; s != nullptr && s->base < 0.5f) m.addItem ("Clean upward onset (made before v2.5)", [self, s = Param::Ptr (s)] { if (self) { s->setBase (1); self->ui.rack.commit(); } });
    if (auto* s = module->type == "multi" ? module->find ("safe") : nullptr; s != nullptr && s->base < 0.5f) m.addItem ("Smooth gain, no crackle (made before v2.6)", [self, s = Param::Ptr (s)] { if (self) { s->setBase (1); self->ui.rack.commit(); } });
    if (auto* s = hosted == nullptr ? module->find ("v27") : nullptr; s != nullptr && s->base < 0.5f) m.addItem ("New sound engine (made before v2.7)", [self, s = Param::Ptr (s)] { if (self) { s->setBase (1); self->ui.rack.commit(); } });
    if (hosted == nullptr) m.addItem ("Reset all settings", [self] { if (! self) return; for (auto* p : self->module->params) p->setBase (p->defaultNorm()); self->ui.rack.commit(); });
    m.addSeparator(); m.addItem ("Remove", [self] { if (! self) return; auto& r = self->ui.rack; const int id = self->module->id; r.removeModule (id); r.commit(); }); return m;
}

//============================================================================== LaneView
LaneView::LaneView (Ui& u, Lane& l) : lane (l), ui (u)
{
    for (auto* b : { &on, &mute, &solo }) addAndMakeVisible (*b); addChildComponent (remove);
    auto flip = [this] (auto& v) { if constexpr (std::is_same_v<std::decay_t<decltype (v)>, Flag>) v.setByUser (! v); else v = ! v; ui.rack.commit(); repaint(); };
    on.onClick = [=, this] { flip (lane.on); }; mute.onClick = [=, this] { flip (lane.mute); }; solo.onClick = [=, this] { flip (lane.solo); };
    remove.onClick = [this] { auto& r = ui.rack; r.shownLanes = lane.id - kLaneIdBase; MessageManager::callAsync ([&r, s = Component::SafePointer<LaneView> (this)] { if (s) r.commit(); }); };
    addAndMakeVisible (view); view.setViewedComponent (&content, false); view.setScrollBarsShown (true, false); view.setScrollBarThickness (6); content.addAndMakeVisible (add); add.setButtonText ("+ FX"); add.setColour (TextButton::buttonColourId, col::panel.brighter (0.03f)); add.setColour (TextButton::textColourOffId, col::dim); add.onClick = [this] { openBrowser (&add, -1); };
    for (auto* p : lane.params) { auto* c = mix.add (new ParamControl (ui, &lane, p)); c->accent = col::dim.brighter (0.3f); addAndMakeVisible (c); } ui.tickers.add (this); sync();
    content.onPaint = [this] (Graphics& g)
    {
        if (! ui.compact) return; for (auto* c : cards) { Path p; const float x = (float) c->getRight() + 8, y = (float) content.getHeight() * 0.5f; p.startNewSubPath (x - 4.5f, y); p.lineTo (x + 4.5f, y); p.startNewSubPath (x + 1, y - 3.5f); p.lineTo (x + 4.5f, y); p.lineTo (x + 1, y + 3.5f); g.setColour (col::macro.withAlpha (0.8f)); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded)); }
    };
}
LaneView::~LaneView() { ui.tickers.remove (this); view.setViewedComponent (nullptr, false); }
void LaneView::sync()
{
    OwnedArray<ModuleCard> next; const bool had = ! cards.isEmpty(); ModuleCard* fresh = nullptr;
    for (auto* m : lane.modules) { ModuleCard* found = nullptr; for (int i = 0; i < cards.size(); ++i) if (cards[i]->module.get() == m) { found = cards.removeAndReturn (i); break; } if (found == nullptr) { found = fresh = new ModuleCard (ui, m); content.addAndMakeVisible (found); } next.add (found); }
    cards.clear(); cards.swapWith (next); resized(); repaint();
    if (ui.compact && fresh != nullptr && had) { const int x0 = view.getViewPositionX(); if (fresh->getRight() + 90 > x0 + view.getWidth()) view.setViewPosition (jmin (fresh->getX() - 4, fresh->getRight() + 90 - view.getWidth()), 0); else if (fresh->getX() < x0) view.setViewPosition (fresh->getX() - 4, 0); }
}
bool LaneView::parallelSide() const { const int i = lane.id - kLaneIdBase; return i < ui.rack.getBands() || lane.link || (i > ui.rack.getBands() && ui.rack.lane (i - 1).link); }
Rectangle<int> LaneView::meterArea() const { return { getWidth() - 13, getHeight() - footerH + 5, 7, footerH - 11 }; }
// Compact: effects from left to right at full height; scrolls sideways only if they do not fit
void LaneView::layoutRow (Rectangle<int> r)
{
    for (auto* b : { &on, &mute, &solo, &remove }) b->setVisible (false); r = r.reduced (4, 4); auto k = r.removeFromLeft (54); const int mh = jmin (64, k.getHeight() / jmax (1, mix.size())); k = k.withSizeKeepingCentre (k.getWidth(), mh * mix.size()); for (auto* m : mix) { m->setVisible (true); m->setBounds (k.removeFromTop (mh)); } r.removeFromLeft (6);
    view.setScrollBarsShown (false, true); view.setBounds (r); constexpr int gap = 16, addW = 62; int viewW = 130, tot = 0; bool fits = false;
    for (int w : { 200, 170, 145, 120 }) { tot = addW; for (auto* c : cards) tot += c->idealWidth (r.getHeight(), w) + gap; if (tot <= r.getWidth()) { viewW = w; fits = true; break; } }
    const int h = r.getHeight() - (fits ? 0 : 9); tot = addW; if (! fits) for (auto* c : cards) tot += c->idealWidth (h, viewW) + gap; int x = 0;
    for (auto* c : cards) { const int w = c->idealWidth (h, viewW); c->setBounds (x, 0, w, h); c->resized(); x += w + gap; } add.setBounds (x, 0, addW, h); content.setSize (jmax (x + addW, r.getWidth()), h); content.repaint();
}
void LaneView::resized()
{
    if (ui.compact) { layoutRow (getLocalBounds()); return; } view.setScrollBarsShown (true, false); auto r = getLocalBounds(); on.setVisible (true); auto h = r.removeFromTop (headerH).reduced (5, 4); if (remove.isVisible()) remove.setBounds (h.removeFromRight (18)); const bool roomy = getWidth() > 124; solo.setVisible (roomy); mute.setVisible (roomy); if (roomy) { solo.setBounds (h.removeFromRight (21)); mute.setBounds (h.removeFromRight (21)); } on.setBounds (h.removeFromRight (21));
    for (auto* m : mix) m->setVisible (true); { auto f = r.removeFromBottom (footerH).reduced (4, 3); f.removeFromRight (12); const int w = jmin (84, f.getWidth() / 3); f = f.withSizeKeepingCentre (3 * w, f.getHeight()); for (int i = 0; i < mix.size(); ++i) mix[i]->setBounds (f.getX() + i * w, f.getY(), w, f.getHeight()); }
    view.setBounds (r); int tot = 4; const int full = r.getWidth(); for (auto* c : cards) tot += c->idealHeight (full - 8) + 5; tot += 32; const int cw = tot > r.getHeight() ? full - 7 : full; int y = 4;
    for (auto* c : cards) { const int hh = c->idealHeight (cw - 8); c->setBounds (4, y, cw - 8, hh); c->resized(); y += hh + 5; } add.setBounds (4, y, cw - 8, 26); content.setSize (cw, jmax (y + 30, r.getHeight()));
}
void LaneView::tick()
{
    if (! isVisible()) return; auto& rk = ui.rack; const int i = lane.id - kLaneIdBase, b = rk.getBands(), k = i < b ? b * 8 + i : 0; if (k != band || lane.on != shownOn) { band = k; shownOn = lane.on; repaint(); }
    if (const bool x = ! ui.compact && i > 0 && i >= b && i == rk.visibleLanes() - 1 && ! rk.laneUsed (i); x != remove.isVisible()) { remove.setVisible (x); resized(); } if (ui.compact) return;
    on.setToggleState (lane.on, dontSendNotification); mute.setToggleState (lane.mute, dontSendNotification); solo.setToggleState (lane.solo, dontSendNotification);
    if (meter.step (lane.peak.load())) repaint (meterArea().expanded (1)); if (const int q = roundToInt (meter.v * 10); q != railLevel) { railLevel = q; repaint (0, headerH - 3, getWidth(), 6); }
}
void LaneView::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); col::surface (g, r, 7, col::panel); if (ui.compact) return; g.setColour (lane.on ? col::text : col::dim); g.setFont (uiFont (14, true));
    g.drawFittedText (band != 0 ? SplitBar::bandName (band / 8, band % 8) : "Lane " + lane.name, 10, 0, on.getX() - 12, headerH, Justification::centredLeft, 1, 0.7f);
    { Path rail; rail.startNewSubPath (0, headerH); rail.lineTo (r.getRight(), headerH); const float v = lane.on && ! lane.mute ? meter.v : 0; col::glow (g, rail, col::track.interpolatedWith (parallelSide() ? col::link : col::macro, 0.15f + 0.85f * v), 1.2f, v * 1.3f); }
    g.setColour (col::line.withAlpha (0.55f)); g.fillRect (8.0f, r.getBottom() - footerH, r.getWidth() - 16, 1.0f); col::meter (g, meterArea().toFloat(), meter.v, true, meter.hold);
}
void LaneView::paintOverChildren (Graphics& g)
{
    // In Compact the row scrolls sideways: a card cut in half at the edge should not look chopped, it fades softly and an arrow shows that there is more
    if (ui.compact) for (const bool right : { false, true })
    {
        if ((right ? content.getWidth() - view.getViewPositionX() - view.getWidth() : view.getViewPositionX()) <= 4) continue; auto a = view.getBounds().withHeight (content.getHeight()); a = right ? a.removeFromRight (30) : a.removeFromLeft (30); if (! g.clipRegionIntersects (a)) continue;
        const auto f = a.toFloat(); const float x0 = right ? f.getX() : f.getRight(), x1 = right ? f.getRight() : f.getX(), s = right ? 1.0f : -1.0f, x = x1 - 9 * s, y = f.getCentreY(); ColourGradient fade (col::panel.withAlpha (0.0f), x0, 0, col::panel, x1, 0, false); fade.addColour (0.65, col::panel.withAlpha (0.88f)); g.setGradientFill (fade); g.fillRect (f);
        Path p; p.startNewSubPath (x - 2.5f * s, y - 5); p.lineTo (x + 2.5f * s, y); p.lineTo (x - 2.5f * s, y + 5); g.setColour (col::text.withAlpha (0.8f)); g.strokePath (p, PathStrokeType (1.7f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    if (! lane.on) { g.setColour (col::bg.withAlpha (0.45f)); g.fillRoundedRectangle (getLocalBounds().withTrimmedTop (ui.compact ? 0 : headerH + 1).toFloat(), 6); }
    if (dropIndex >= 0 && ui.compact) { const int cx = dropIndex < cards.size() ? cards[dropIndex]->getX() - 8 : cards.isEmpty() ? 2 : cards.getLast()->getRight() + 8; g.setColour (col::macro); g.fillRoundedRectangle ((float) (cx + view.getX() - view.getViewPositionX()) - 1.5f, 4.0f, 3.0f, (float) getHeight() - 8, 1.5f); }
    else if (dropIndex >= 0) { int y = 2; if (dropIndex < cards.size()) y = cards[dropIndex]->getY() - 3; else if (! cards.isEmpty()) y = cards.getLast()->getBottom() + 2; y += view.getY() - view.getViewPositionY(); g.setColour (col::macro); g.fillRoundedRectangle (4, (float) y, (float) getWidth() - 8, 3, 1.5f); }
}
int LaneView::indexAt (Point<int> pt) const { if (ui.compact) { const int x = pt.x + view.getViewPositionX() - view.getX(); for (int i = 0; i < cards.size(); ++i) if (x < cards[i]->getBounds().getCentreX()) return i; return cards.size(); } int y = pt.y; y += view.getViewPositionY() - view.getY(); for (int i = 0; i < cards.size(); ++i) if (y < cards[i]->getBounds().getCentreY()) return i; return cards.size(); }
void LaneView::itemDragMove (const SourceDetails& d) { const int i = indexAt (d.localPosition); if (i != dropIndex) { dropIndex = i; repaint(); } }
void LaneView::itemDropped (const SourceDetails& d)
{
    const int id = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue(), pos = indexAt (d.localPosition), li = lane.id - kLaneIdBase; dropIndex = -1; repaint(); const bool copy = ModifierKeys::getCurrentModifiersRealtime().isCtrlDown();
    if (copy) ui.rack.duplicateModule (id, li, pos); else ui.rack.moveModule (id, li, pos); ui.rack.commit();
}

void LaneView::openBrowser (Component* anchor, int position)
{
    Component::SafePointer<LaneView> self (this);
    auto b = std::make_unique<EffectBrowser> ([self, position] (const EffectBrowser::Item& it) { if (! self) return; if (it.type == "vst3") self->addHosted (it.path, position); else { self->ui.rack.addInternal (self->lane.id - kLaneIdBase, position, it.type); self->ui.rack.commit(); } },
        [self, position] { if (! self) return; self->chooser = std::make_unique<FileChooser> ("Choose VST3", File::getSpecialLocation (File::globalApplicationsDirectory).getChildFile ("Common Files/VST3"), "*.vst3"); self->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [self, position] (const FileChooser& c) { if (self && c.getResult() != File()) self->addHosted (c.getResult().getFullPathName(), position); }); });
    b->root = ui.root; CallOutBox::launchAsynchronously (std::move (b), ui.root->getLocalArea (anchor, anchor->getLocalBounds()), ui.root);
}
void LaneView::addHosted (const String& path, int position)
{
    if (! ui.rack.pluginHost->isBlocked (path)) { loadPath (path, position); return; }
    Component::SafePointer<LaneView> self (this);
    AlertWindow::showAsync (MessageBoxOptions().withIconType (MessageBoxIconType::WarningIcon).withTitle ("This plugin crashed last time").withMessage ("FL Studio closed while loading it. Save your project before trying again.").withButton ("Load anyway", 1).withButton ("Cancel", 0).withAssociatedComponent (ui.root), [self, path, position] (int r) { if (self && r == 1) self->loadPath (path, position); });
}
void LaneView::loadPath (const String& path, int position)
{
    String err; auto found = HostedModule::describe (path, err); if (found.empty()) { if (err.startsWith ("Blocked")) err << ". Raf loads plugins from the standard VST3 folder only: move it to " << ui.rack.pluginHost->vst3Folders().joinIntoString (" or ") << " and choose Rescan."; ui.error ("Could not open plugin", File (path).getFileNameWithoutExtension() + ": " + err); return; }
    Component::SafePointer<LaneView> self (this);
    auto go = [self, position] (const PluginDescription& d) { if (! self) return; String e; auto m = self->ui.rack.addHosted (self->lane.id - kLaneIdBase, position, d, e); if (m == nullptr) { self->ui.error ("Could not open plugin", d.name + ": " + e); return; } self->ui.rack.commit(); if (auto* h = dynamic_cast<HostedModule*> (m.get())) h->showWindow (self->ui.root); };
    if (found.size() == 1) { go (found[0]); return; }
    PopupMenu m; for (auto& d : found) m.addItem (d.name, [go, d] { go (d); }); m.showMenuAsync (PopupMenu::Options().withTargetComponent (add));      // several plugins in one file (e.g. WaveShell)
}

//============================================================================== ModulatorCard
ModulatorCard::ModulatorCard (Ui& u, Modulator::Ptr m) : mod (std::move (m)), ui (u), handle (u, mod->id)
{
    addAndMakeVisible (handle); addAndMakeVisible (close); close.onClick = [this] { const int id = mod->id; auto& r = ui.rack; MessageManager::callAsync ([&r, id, u2 = &ui, s = Component::SafePointer<ModulatorCard> (this)] { if (! s) return; if (u2->assign == id) u2->assign = -1; r.removeModulator (id); r.commit(); }); };
    if (auto* e = dynamic_cast<Envelope*> (mod.get())) { envView = std::make_unique<EnvelopeView> (ui, *e); addAndMakeVisible (*envView); }
    if (mod->mseg() != nullptr) { lfoView = std::make_unique<LfoView> (ui, *mod); addAndMakeVisible (*lfoView); addChildComponent (grid4); grid4.setTooltip ("Grid Snap for the drawn shape"); grid4.setColour (TextButton::buttonColourId, col::cardHi); grid4.onClick = [this] { lfoView->gridMenu().showMenuAsync (PopupMenu::Options().withTargetComponent (grid4)); }; shownWide = wide(); }
    history.assign (120, 0.0f); rebuildParams(); ui.tickers.add (this);
}
ModulatorCard::~ModulatorCard() { ui.tickers.remove (this); }
int ModulatorCard::visibleHash() const { return hashOf (*mod); }
void ModulatorCard::rebuildParams() { hash = visibleHash(); controls.clear(); for (auto* p : mod->params) if (paramShown (*mod, *p)) { auto* c = controls.add (new ParamControl (ui, mod.get(), p)); c->valueRow = envView != nullptr; addAndMakeVisible (c); } resized(); }
void ModulatorCard::tick()
{
    if (! isVisible()) return; if (visibleHash() != hash) rebuildParams(); if (mod->connected != lastConnected) { lastConnected = mod->connected; repaint(); } const auto c = col::source (ui.rack, mod->id); for (auto* k : controls) if (k->accent != c) { k->accent = c; k->repaint(); }
    if (envView) { envView->refresh(); return; }
    if (lfoView)
    {
        const bool own = lfoView->custom(); if (own) grid4.setButtonText ("Snap " + LfoView::gridName (mod->mseg()->grid)); lfoView->refresh();
        if (own != shownWide) { shownWide = own; if (auto* s = findParentComponentOfClass<ModStrip>()) s->resized(); resized(); repaint(); } return;      // the drawing screen needs a wide card
    }
    if (auto* t = tracker())      // the note read, in steps of 5 cents
    {
        t->watch = (int) (ui.rack.rate() * 0.25); const float now = t->knownUi ? std::round (t->noteUi * 20) + std::round (t->clarityUi * 40) * 1.0e-2f + (t->holdUi ? 5000.0f : 0.0f) + t->params[PitchTracker::conf]->base * 3 : -1.0f;
        if (! exactlyEqual (now, shown)) { shown = now; repaint (display().expanded (2)); } return;
    }
    float s = ui.assign == mod->id ? 5.0f : 0.0f; int k = 3; for (auto* p : mod->params) s += p->base.load() * (float) (k += 2);
    if (mod->type == "steps") { const int now = playingStep(); if (! juce::exactlyEqual (s, shown)) { shown = s; playing = now; repaint (display().expanded (2)); } else if (now != playing) { for (int i : { playing, now }) if (i >= 0) repaint (StepGrid::column (display(), steps(), i)); playing = now; } return; }      // only the columns that changed
    if (! mod->connected && juce::exactlyEqual (s, shown)) return; shown = s;      // constant when not connected
    history.erase (history.begin()); history.push_back (mod->connected ? mod->out.load() : 0.0f); repaint (display().expanded (2));
}
void ModulatorCard::resized() { auto r = getLocalBounds(); auto h = r.removeFromTop (24); handle.setBounds (h.removeFromLeft (24).translated (2, 0)); close.setBounds (h.removeFromRight (22)); if (envView) { r.reduce (6, 0); const int cols = getWidth() < 440 ? 5 : 9, rows = (controls.size() + cols - 1) / cols, ch = rows > 1 ? jlimit (52, 66, (r.getHeight() - 58) / rows) : 68; auto k = r.removeFromBottom (rows * ch + 2); envView->setBounds (r.withTrimmedTop (1).withTrimmedBottom (3)); const int w = k.getWidth() / cols; for (int i = 0; i < controls.size(); ++i) controls[i]->setBounds (k.getX() + (i % cols) * w, k.getY() + (i / cols) * ch, w, ch - 2); return; } if (lfoView) { lfoView->setBounds (display()); grid4.setVisible (lfoView->custom()); grid4.setBounds (h.removeFromRight (74).reduced (2, 3)); } r.removeFromTop (displayH() + 6); r.reduce (5, 0); const int n = columns(), w = r.getWidth() / n, ch = jlimit (48, 60, r.getHeight() / jmax (1, (controls.size() + n - 1) / n)); for (int i = 0; i < controls.size(); ++i) controls[i]->setBounds (r.getX() + (i % n) * w, r.getY() + (i / n) * ch, w, ch); }
void ModulatorCard::paint (Graphics& g)
{
    const auto c = col::source (ui.rack, mod->id); auto r = getLocalBounds().toFloat(); col::surface (g, r, 5, col::card); if (ui.assign == mod->id) col::frame (g, r, 5.75f, 1.5f, c);
    g.setColour (col::text); g.setFont (uiFont (12.5f, true)); g.drawText (ui.rack.sourceName (mod->id), 30, 0, getWidth() - 56, 24, Justification::centredLeft);
    if (! mod->connected) { g.setColour (col::dim); g.setFont (monoFont (9.5f)); g.drawText ("not connected", 30, 0, getWidth() - 56 - (grid4.isVisible() ? 78 : 0), 24, Justification::centredRight); }
    if (envView || lfoView) return; if (tracker() != nullptr) { paintPitch (g, display().toFloat(), c); return; }
    auto d = display().toFloat(); if (mod->type != "steps") { g.setColour (col::line); g.fillRoundedRectangle (d, 4); } auto in = d.reduced (4, 5);
    if (mod->type == "steps")
    {
        grid.paint (g, display(), { steps(), bipolar(), c, [this, f = mod->indexOf ("s0")] (int i) { return mod->params[f + i]->base.load(); }, mod->find ("glide")->base > 0.004f ? std::function<float (float)> ([this] (float x) { return mod->shapeAt (x); }) : nullptr }, playingStep());
    }
    else { Path p; for (size_t i = 0; i < history.size(); ++i) { const float x = in.getX() + in.getWidth() * (float) i / (float) (history.size() - 1), y = in.getBottom() - jlimit (0.0f, 1.0f, mod->type == "midi" && history[i] < 0 ? 0.0f : history[i]) * in.getHeight(); if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); } g.setColour (c); g.strokePath (p, PathStrokeType (1.6f)); }
}
PitchTracker* ModulatorCard::tracker() const { return dynamic_cast<PitchTracker*> (mod.get()); }
// Note name on the left, frequency and deviation on the right, confidence below (line: the Confidence threshold). A held note is written pale
void ModulatorCard::paintPitch (Graphics& g, Rectangle<float> d, Colour c)
{
    auto& t = *tracker(); const bool known = t.knownUi, held = t.holdUi; const float note = t.noteUi, off = (note - std::round (note)) * 100; g.setColour (col::line); g.fillRoundedRectangle (d, 4); auto in = d.reduced (8, 4); auto bar = in.removeFromBottom (5).reduced (0, 1); in.removeFromBottom (2);
    g.setColour (! known ? col::dim : held ? c.withMultipliedAlpha (0.5f) : c); g.setFont (uiFont (27, true)); g.drawText (known ? PitchTracker::noteName (note) : "--", in.withWidth (86), Justification::centredLeft, false);
    g.setFont (monoFont (10.5f)); auto side = in.withTrimmedLeft (90); auto line = side.removeFromTop (side.getHeight() * 0.5f); g.setColour (known && ! held ? col::text : col::dim); if (known) { const float hz = 440 * std::pow (2.0f, (note - 69) / 12); g.drawText ((hz < 200 ? String (hz, 1) : String (roundToInt (hz))) + " Hz", line, Justification::centredRight, false); g.setColour (col::dim); g.drawText (held ? "held" : (off >= 0 ? "+" : "") + String (roundToInt (off)) + " cent", side, Justification::centredRight, false); } else g.drawText ("listening", line, Justification::centredRight, false);
    g.setColour (col::track); g.fillRoundedRectangle (bar, 1.5f); g.setColour (held ? col::dim : c); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, t.clarityUi.load())), 1.5f); const auto& p = *t.params[PitchTracker::conf]; g.setColour (col::text); g.fillRect (bar.getX() + bar.getWidth() * jlimit (0.0f, 1.0f, p.def.toValue (p.base)) - 0.5f, bar.getY() - 1.5f, 1.5f, bar.getHeight() + 3);
}
int ModulatorCard::steps() const { auto* p = mod->find ("len"); return jlimit (1, kSeqSteps, roundToInt (p->def.toValue (p->base))); }
bool ModulatorCard::bipolar() const { return mod->find ("bi")->base >= 0.5f; }
int ModulatorCard::playingStep() const { return mod->connected ? jmin (steps() - 1, (int) (mod->phaseUi.load() * (float) steps())) : -1; }
void ModulatorCard::drawStep (Point<float> pt, bool snap)
{
    const bool bi = bipolar(); const int i = StepGrid::stepAt (display(), steps(), pt.x), f = mod->indexOf ("s0"); float v = erasing ? (bi ? 0.5f : 0.0f) : StepGrid::valueAt (display(), pt.y, bi); if (snap && ! erasing) v = std::round (v * 8) / 8;
    StepGrid::line (lastStep < 0 ? i : lastStep, lastStep < 0 ? v : lastV, i, v, [this, f] (int k, float x) { mod->params[f + k]->setBase (x); }); lastStep = i; lastV = v; repaint (display());
}
void ModulatorCard::patternMenu()
{
    PopupMenu m; Component::SafePointer<ModulatorCard> s (this); auto fill = [s] (auto fn) { if (! s) return; const int f = s->mod->indexOf ("s0"); for (int i = 0; i < kSeqSteps; ++i) s->mod->params[f + i]->setBase (fn (i)); s->ui.rack.commit(); }; const float zero = bipolar() ? 0.5f : 0.0f;
    m.addItem ("Randomize", [fill] { fill ([] (int) { return Random::getSystemRandom().nextFloat(); }); }); m.addItem ("Ramp up", [fill] { fill ([] (int i) { return (float) (i % 16) / 15.0f; }); }); m.addItem ("Ramp down", [fill] { fill ([] (int i) { return 1 - (float) (i % 16) / 15.0f; }); }); m.addItem ("Clear", [fill, zero] { fill ([zero] (int) { return zero; }); }); m.showMenuAsync (PopupMenu::Options());
}
void ModulatorCard::mouseDown (const MouseEvent& e)
{
    if (mod->type != "steps") return; if (! display().contains (e.getPosition())) { if (e.mods.isPopupMenu()) patternMenu(); return; }
    drawing = true; erasing = e.mods.isPopupMenu(); lastStep = -1; drawStep (e.position, e.mods.isShiftDown());
}
void ModulatorCard::mouseDrag (const MouseEvent& e) { if (drawing) drawStep (e.position, e.mods.isShiftDown()); }
void ModulatorCard::mouseUp (const MouseEvent&) { if (drawing) { drawing = false; ui.rack.commit(); } }
void ModulatorCard::mouseDoubleClick (const MouseEvent& e) { if (mod->type != "steps" || ! display().contains (e.getPosition())) return; erasing = true; lastStep = -1; drawStep (e.position, false); erasing = false; ui.rack.commit(); }
//============================================================================== LaneTab
LaneTab::LaneTab (Ui& u, Lane& l, std::function<void()> f) : lane (l), ui (u), pick (std::move (f))
{
    setTooltip ("Click: show this lane's effects.  Drop an effect here to move it."); for (auto* b : { &on, &mute, &solo }) addAndMakeVisible (*b); auto flip = [this] (auto& v) { if constexpr (std::is_same_v<std::decay_t<decltype (v)>, Flag>) v.setByUser (! v); else v = ! v; ui.rack.commit(); repaint(); };
    on.onClick = [=, this] { flip (lane.on); }; mute.onClick = [=, this] { flip (lane.mute); }; solo.onClick = [=, this] { flip (lane.solo); }; ui.tickers.add (this);
}
LaneTab::~LaneTab() { ui.tickers.remove (this); }
String LaneTab::title() const
{
    const int b = ui.rack.getBands(), i = index(), room = mute.getX() - on.getRight(); if (i < b) { const auto n = SplitBar::bandName (b, i); if (room >= 42 || ! n.containsChar ('-')) return n; return n.substring (0, 1) + n.fromFirstOccurrenceOf ("-", false, false).substring (0, 1); } return room >= 46 ? "Lane " + lane.name : lane.name;
}
void LaneTab::resized()
{
    auto r = getLocalBounds().withTrimmedBottom (5).reduced (3, 2); const int w = getWidth() < 96 ? 17 : 20; on.setBounds (r.removeFromLeft (w)); solo.setBounds (r.removeFromRight (w)); mute.setBounds (r.removeFromRight (w));
}
void LaneTab::tick()
{
    if (! isVisible()) return; on.setToggleState (lane.on, dontSendNotification); mute.setToggleState (lane.mute, dontSendNotification); solo.setToggleState (lane.solo, dontSendNotification); if (meter.step (lane.peak.load())) repaint (bar().expanded (1));
    if (const int k = (ui.proc.uiLane == index() ? 1 : 0) + (lane.on ? 2 : 0) + ui.rack.getBands() * 4 + lane.modules.size() * 32; k != shown) { shown = k; repaint(); }
}
void LaneTab::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); const bool sel = ui.proc.uiLane == index(); col::surface (g, r, 5, sel ? col::cardHi : isMouseOver (true) ? col::card : col::panel); if (sel || drop) col::frame (g, r, 5.6f, 1.2f, drop ? col::link : col::macro);
    auto t = Rectangle<int> (on.getRight() + 3, 0, mute.getX() - on.getRight() - 5, getHeight() - 5); g.setColour (lane.on ? sel ? col::text : col::text.withAlpha (0.8f) : col::dim); g.setFont (uiFont (13, true)); g.drawFittedText (title(), t, Justification::centredLeft, 1, 0.7f);
    if (! lane.modules.isEmpty() && t.getWidth() > 74) { g.setColour (col::dim); g.setFont (monoFont (9.5f)); g.drawText (String (lane.modules.size()) + " FX", t, Justification::centredRight); } col::meter (g, bar().toFloat(), meter.v, false, meter.hold);
}
void LaneTab::mouseDown (const MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) { pick(); return; } auto& r = ui.rack; const int i = index(); PopupMenu m; const bool can = i > 0 && i >= r.getBands() && i == r.visibleLanes() - 1 && ! r.laneUsed (i);
    m.addItem ("Remove empty lane", can, false, [&r, i, s = Component::SafePointer<LaneTab> (this)] { if (s) { r.shownLanes = i; r.commit(); } }); m.showMenuAsync (PopupMenu::Options());
}
void LaneTab::itemDropped (const SourceDetails& d)
{
    drop = false; repaint(); const int id = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue(), n = lane.modules.size(); if (ModifierKeys::getCurrentModifiersRealtime().isCtrlDown()) ui.rack.duplicateModule (id, index(), n); else ui.rack.moveModule (id, index(), n); ui.rack.commit(); pick();
}

//============================================================================== FlowLink
FlowLink::FlowLink (Ui& u, int i) : Button ({}), ui (u), index (i) { setTooltip ("Signal path: click to switch between serial and parallel"); onClick = [this] { if (fixed()) return; auto& l = ui.rack.lane (index); l.link = ! l.link; ui.rack.changed(); ui.rack.commit(); }; ui.tickers.add (this); }
FlowLink::~FlowLink() { ui.tickers.remove (this); }
void FlowLink::tick()
{
    if (! isVisible()) return; level = jmax (Level::norm (ui.rack.lane (index).peak.load()), level * 0.88f); const int s = roundToInt (level * 10) + (parallel() ? 100 : 0) + (fixed() ? 200 : 0); if (s != shown) { shown = s; if (ui.compact) repaint(); else repaint (0, 14, getWidth(), 32); }
}
void FlowLink::paintButton (Graphics& g, bool over, bool)
{
    const float w = (float) getWidth(), y = ui.compact ? (float) getHeight() * 0.5f : (float) LaneView::headerH, half = jmin (6.0f, w * 0.5f - 1), cx = w * 0.5f; const bool par = parallel(), hot = over && ! fixed(); const auto c = (par ? col::link : col::macro).interpolatedWith (col::text, hot ? 0.4f : 0.0f), k = col::track.interpolatedWith (c, 0.35f + 0.65f * level); Path p; p.startNewSubPath (0, y); p.lineTo (w, y);
    if (par) { Path rail (p); col::glow (g, rail, k.withMultipliedAlpha (0.5f), 1.2f, 0); g.setColour (col::bg); g.fillRect (cx - half, y - 9, 2 * half, 18.0f); Path bars; for (float x : { cx - 2.8f, cx + 2.8f }) { bars.startNewSubPath (x, y - 6.5f); bars.lineTo (x, y + 6.5f); } col::glow (g, bars, k, 2.2f, 0.5f + level); return; }
    p.startNewSubPath (cx - 2.5f, y - 4.5f); p.lineTo (cx + 2.5f, y); p.lineTo (cx - 2.5f, y + 4.5f); col::glow (g, p, k, 1.6f, 0.4f + level);
}

//============================================================================== ModTile
ModTile::ModTile (Ui& u, Modulator::Ptr m, std::function<void()> f) : mod (std::move (m)), ui (u), pick (std::move (f)) { setTooltip ("Click: edit.  Drag onto a knob to connect."); setRepaintsOnMouseActivity (true); ui.tickers.add (this); }
ModTile::~ModTile() { ui.tickers.remove (this); }
void ModTile::tick() { if (! isVisible()) return; const float s = (mod->connected ? mod->out.load() : 0.0f) + (ui.selectedMod == mod->id ? 10.0f : 0.0f) + (mod->connected ? 20.0f : 0.0f); if (std::abs (s - shown) > 0.01f) { shown = s; repaint(); } }
void ModTile::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f); const auto c = col::source (ui.rack, mod->id); const bool sel = ui.selectedMod == mod->id; col::surface (g, r, 5, isMouseOver() ? col::cardHi : col::card); if (sel) col::frame (g, r, 5.5f, 1.4f, c);
    const float barY = r.getBottom() - 6; auto top = r.withBottom (barY).reduced (6, 0); g.setColour (c); g.fillEllipse (top.getX(), top.getCentreY() - 3, 6, 6); const auto name = ui.rack.sourceName (mod->id); g.setColour (mod->connected || sel ? col::text : col::dim); g.setFont (uiFont (12, true)); g.drawFittedText (getWidth() < 52 ? name.fromLastOccurrenceOf (" ", false, false) : name, top.withTrimmedLeft (10).toNearestInt(), Justification::centredLeft, 1, 0.7f);
    auto bar = Rectangle<float> (r.getX() + 6, barY, r.getWidth() - 12, 2.5f); g.setColour (col::line); g.fillRoundedRectangle (bar, 1.2f); if (! mod->connected) return; const float v = jlimit (-1.0f, 1.0f, mod->out.load()), x0 = bar.getX() + (mod->type == "lfo" ? bar.getWidth() * 0.5f : 0), x1 = x0 + v * bar.getWidth() * (mod->type == "lfo" ? 0.5f : 1.0f); g.setColour (c); g.fillRect (jmax (bar.getX(), jmin (x0, x1)), bar.getY(), std::abs (x1 - x0), bar.getHeight());
}
void ModTile::mouseDrag (const MouseEvent& e) { if (dragged || e.getDistanceFromDragStart() < 4) return; dragged = true; ui.startSourceDrag (*this, mod->id); }
void ModTile::mouseUp (const MouseEvent&) { if (! dragged) pick(); dragged = false; }

//============================================================================== ModStrip
ModStrip::ModStrip (Ui& u) : ui (u) { addAndMakeVisible (add); add.setButtonText ("+ Mod"); add.setTooltip ("Add a modulator"); add.setColour (TextButton::buttonColourId, col::panel.brighter (0.03f)); add.setColour (TextButton::textColourOffId, col::dim); add.onClick = [this] { addMenu(); }; sync(); }
void ModStrip::addMenu()
{
    PopupMenu m; Component::SafePointer<ModStrip> s (this); const bool room = ui.rack.getModulators().size() < kMaxMods; for (auto& i : getModulatorRegistry()) m.addItem (i.name + "   -   " + i.hint, room, false, [s, t = i.type] { if (! s) return; auto& u = s->ui; if (auto x = u.rack.addModulator (t)) u.selectedMod = x->id; u.rack.commit(); }); m.showMenuAsync (PopupMenu::Options().withTargetComponent (add));
}
void ModStrip::sync()
{
    OwnedArray<ModulatorCard> nc; OwnedArray<ModTile> nt; bool found = false;
    for (auto* m : ui.rack.getModulators())
    {
        found |= m->id == ui.selectedMod; ModulatorCard* c = nullptr; for (int i = 0; i < cards.size(); ++i) if (cards[i]->mod.get() == m) { c = cards.removeAndReturn (i); tiles.move (i, 0); nt.add (tiles.removeAndReturn (0)); break; }
        if (c == nullptr) { c = new ModulatorCard (ui, m); addChildComponent (c); auto* t = nt.add (new ModTile (ui, m, [this, id = m->id] { ui.selectedMod = id; resized(); repaint(); })); addChildComponent (t); } nc.add (c);
    }
    cards.clear(); tiles.clear(); cards.swapWith (nc); tiles.swapWith (nt); if (! found) ui.selectedMod = cards.isEmpty() ? -1 : cards.getLast()->mod->id; resized(); repaint();
}
// Full cards if all of them fit; otherwise the editor of the selected one + tiles for the rest. No scroll bar
void ModStrip::resized()
{
    auto r = getLocalBounds(); const int n = cards.size(); int tot = 0; for (auto* c : cards) tot += c->idealWidth() + 6; const bool all = ! ui.compact && tot + 70 <= r.getWidth(); ModulatorCard* sel = nullptr; for (auto* c : cards) if (c->mod->id == ui.selectedMod) sel = c;
    for (auto* c : cards) c->setVisible (all || c == sel); for (auto* t : tiles) t->setVisible (! all);
    if (ui.compact) { auto top = r.removeFromTop (28); add.setBounds (top.removeFromRight (n == 0 ? top.getWidth() : 58)); if (n > 0) { top.removeFromRight (4); const int w = jmin (96, (top.getWidth() + 3) / n); for (auto* t : tiles) t->setBounds (top.removeFromLeft (w).withTrimmedRight (3)); } r.removeFromTop (5); if (sel) sel->setBounds (r); return; }
    if (all) { for (auto* c : cards) { c->setBounds (r.removeFromLeft (c->idealWidth())); r.removeFromLeft (6); } add.setBounds (r.removeFromLeft (64)); return; }
    if (sel) { sel->setBounds (r.removeFromLeft (sel->idealWidth())); r.removeFromLeft (6); } add.setBounds (r.removeFromRight (64)); r.removeFromRight (6); const int rows = n > 12 ? 4 : 3, cols = jmax (2, (n + rows - 1) / rows), w = jmin (150, r.getWidth() / cols), h = r.getHeight() / rows;
    for (int i = 0; i < n; ++i) tiles[i]->setBounds (Rectangle<int> (r.getX() + (i / rows) * w, r.getY() + (i % rows) * h, w, h).withTrimmedRight (4).withTrimmedBottom (i % rows < rows - 1 ? 4 : 0));
}
void ModStrip::paint (Graphics& g) { if (cards.isEmpty() && ! ui.compact) { g.setColour (col::dim); g.setFont (uiFont (13)); g.drawText ("Add a modulator, then drag its handle onto any knob.", add.getRight() + 16, 0, getWidth() - add.getRight() - 16, getHeight(), Justification::centredLeft); } }