#include "PluginEditor.h"

using namespace juce;

RafEditor::RafEditor (RafProcessor& p) : AudioProcessorEditor (p), proc (p), ui { p, p.rack }
{
    setOpaque (true); /* otherwise the whole window repaints every frame */ setLookAndFeel (&look); ui.root = this; setWantsKeyboardFocus (true); ui.embed = [this] (HostedModule* h) { MessageManager::callAsync ([s = Component::SafePointer<RafEditor> (this), m = HostedModule::Ptr (h)] { if (s) s->toggleEmbed (m.get()); }); }; ui.expand = [this] (Module* m) { MessageManager::callAsync ([s = Component::SafePointer<RafEditor> (this), k = Module::Ptr (m)] { if (s) s->toggleEditor (k.get()); }); };
    for (auto* c : std::initializer_list<Component*> { &preset, &save, &prev, &next, &undo, &redo, &themeButton, &modeLanes, &modeMulti, &modeMs, &viewFull, &viewCompact, &addLane, &slotA, &slotB, &slotCopy, &padOn, &scopeOn, &deltaOn, &match, &live }) addAndMakeVisible (c);
    live.setButtonText ("Live"); live.setTooltip ("Low latency mode for live playing; bypassed automatically during offline render"); live.onClick = [this] { proc.rack.setLive (! proc.rack.isLive()); if (proc.rack.onEdited) proc.rack.onEdited(); sync(); }; addChildComponent (guardLive);
    match.setButtonText ("Match"); match.setTooltip ("Match: sets Output once so the rack is as loud as its input. Press it while audio plays; it listens for about a second. Ctrl+Z restores Output"); match.onClick = [this] { if (proc.rack.isMatching()) proc.rack.cancelMatch(); else proc.rack.startMatch(); matchShow = 0; watchMatch(); }; matchSeen = proc.rack.matchNote.serial;
    padOn.onClick = [this] { setPad (! proc.showPad); }; scopeOn.onClick = [this] { setScope (! proc.showScope); }; deltaOn.onClick = [this] { proc.rack.delta = ! proc.rack.delta; watchDelta(); }; addChildComponent (deltaNote); deltaNote.setTooltip ("You are hearing only a difference signal. Click to turn every Delta off");
    deltaNote.onClick = [this] { proc.rack.delta = false; for (int i = 0; i < kNumLanes; ++i) for (auto* m : proc.rack.lane (i).modules) m->delta = false; watchDelta(); };
    auto pair = [] (TextButton& a, TextButton& b, const char* x, const char* y, const char* tip) { a.setButtonText (x); b.setButtonText (y); a.setTooltip (tip); b.setTooltip (tip); a.setConnectedEdges (Button::ConnectedOnRight); b.setConnectedEdges (Button::ConnectedOnLeft); };
    pair (modeLanes, modeMulti, "Lanes", "Multiband", "Lanes: lanes run in series or parallel.  Multiband: the first lanes process 3-4 frequency bands.  Mid/Side: the first lane hears only the centre, the second only the sides"); modeMs.setButtonText ("Mid/Side"); modeMs.setTooltip (modeLanes.getTooltip()); modeMulti.setConnectedEdges (Button::ConnectedOnLeft | Button::ConnectedOnRight); modeMs.setConnectedEdges (Button::ConnectedOnLeft); pair (viewFull, viewCompact, "Full", "Compact", "Compact: a slim panel to park at the bottom of FL Studio");
    pair (slotA, slotB, "A", "B", "Compare two versions of the rack. B starts as a copy of A; each side has its own undo history"); slotA.onClick = [this] { pickSlot (0); }; slotB.onClick = [this] { pickSlot (1); }; slotCopy.setTooltip ("Copy the open side to the other one"); slotCopy.onClick = [this] { copySlot(); };
    auto bands = [this] (int n) { const int b = proc.rack.getBands(); if (n > kMidSide ? b > kMidSide : b == n) return; proc.rack.setBands (n); proc.rack.commit(); }; modeLanes.onClick = [=] { bands (0); }; modeMulti.onClick = [=] { bands (3); }; modeMs.onClick = [=] { bands (kMidSide); }; viewFull.onClick = [this] { setCompact (false); }; viewCompact.onClick = [this] { setCompact (true); };
    addLane.setButtonText ("+ Lane"); addLane.setTooltip ("Add a lane (up to 7)"); addLane.onClick = [this] { proc.rack.shownLanes = jmin (kNumLanes, proc.rack.visibleLanes() + 1); if (ui.compact) proc.uiLane = proc.rack.shownLanes - 1; proc.rack.commit(); };
    preset.setTooltip ("Patch browser"); preset.onClick = [this] { openBrowser(); }; addChildComponent (scrim); scrim.onClick = [this] { closeOverlay(); }; save.setButtonText ("Save"); save.setTooltip ("Save the rack as a patch"); save.onClick = [this] { openSave(); }; prev.onClick = [this] { stepPatch (-1); }; next.onClick = [this] { stepPatch (1); }; undo.onClick = [this] { proc.rack.undo(); }; redo.onClick = [this] { proc.rack.redo(); };
    themeButton.setTooltip ("Theme"); themeButton.onClick = [this] { themeMenu(); }; ui.compact = proc.uiCompact;
    buildUi(); proc.rack.addChangeListener (this); themes->addChangeListener (this); setResizable (true, true); applyMode(); startTimerHz (30);
}

// Each view remembers its own size
void RafEditor::applyMode()
{
    const int w = ui.compact ? proc.uiCompactW : proc.uiWidth, h = ui.compact ? proc.uiCompactH : proc.uiHeight; { const ScopedValueSetter<bool> sv (switching, true); /* the limits must not resize the window at once and overwrite the saved size */ if (ui.compact) setResizeLimits (980, 330, 2600, 560); else setResizeLimits (1080, 640, 2600, 1600); setSize (w, h); } sync(); resized();
}
void RafEditor::setPad (bool on) { proc.showPad = on; dock->sync(); sync(); if (proc.rack.onEdited) proc.rack.onEdited(); }
void RafEditor::setScope (bool on) { proc.showScope = on; dock->sync(); sync(); if (proc.rack.onEdited) proc.rack.onEdited(); }
// While Delta is on a blinking red warning stays in the top bar; a click turns every Delta off
void RafEditor::watchDelta()
{
    if (const bool l = proc.rack.playsLive() && proc.rack.protection() != 0; l != guardLive.isVisible()) { guardLive.setVisible (l); guardLive.toFront (false); } if (live.getToggleState() != proc.rack.isLive()) live.setToggleState (proc.rack.isLive(), dontSendNotification);
    int n = proc.rack.delta ? 1 : 0; String what = n ? "Master" : ""; for (int i = 0; i < kNumLanes; ++i) for (auto* m : proc.rack.lane (i).modules) if (m->delta) { ++n; what = m->name; }
    deltaOn.setToggleState (proc.rack.delta, dontSendNotification); if (n == 0) { deltaBeat = 0; if (deltaNote.isVisible()) { deltaNote.setVisible (false); repaint (hintArea); } return; }
    const bool roomy = deltaNote.getWidth() >= 110; deltaNote.setButtonText (n > 1 ? String (n) + (roomy ? " Deltas on" : " Deltas") : roomy ? "Delta: " + what : "Delta on"); if (! deltaNote.isVisible()) { deltaNote.setVisible (true); deltaNote.toFront (false); repaint (hintArea); } if (++deltaBeat % 16 == 1) deltaNote.setColour (TextButton::buttonColourId, deltaBeat % 32 == 1 ? col::warn : col::warn.interpolatedWith (col::ink (col::warn).contrasting(), 0.3f));      // only the background pulses: the text stays readable
}
// The button is lit while measuring; the result stays on it for two seconds
void RafEditor::watchMatch()
{
    const auto& n = proc.rack.matchNote; const bool on = proc.rack.isMatching(); if (n.serial != matchSeen) { matchSeen = n.serial; matchShow = 60; } else if (matchShow > 0) --matchShow;
    const String t = on ? "Listening" : matchShow == 0 ? "Match" : ! n.ok ? "No signal" : (n.db > 0.04f ? "+" : "") + String (n.db, 1) + (n.limited ? " max" : " dB"); if (t != match.getButtonText()) match.setButtonText (t); if (on != match.getToggleState()) match.setToggleState (on, dontSendNotification);
}
void RafEditor::setCompact (bool c) { if (c == ui.compact) return; closeOverlay(); closeDrawer(); closeEditor(); ui.compact = proc.uiCompact = c; applyMode(); if (proc.rack.onEdited) proc.rack.onEdited(); }
int RafEditor::shownLaneCount() const { return proc.rack.visibleLanes(); }
void RafEditor::pickSlot (int s)
{
    auto& r = proc.rack; if (s == r.activeSlot()) return; closeDrawer(); closeEditor(); if (r.otherSlotUsed()) std::swap (proc.patchKey, proc.otherPatchKey); else proc.otherPatchKey = proc.patchKey; r.switchSlot (s);
}
void RafEditor::copySlot() { proc.otherPatchKey = proc.patchKey; proc.rack.copySlot(); }
RafEditor::~RafEditor()
{
    stopTimer(); closeDrawer (false); closeEditor(); themes->removeChangeListener (this); proc.rack.removeChangeListener (this); for (int i = 0; i < kNumLanes; ++i) for (auto* m : proc.rack.lane (i).modules) if (auto* h = dynamic_cast<HostedModule*> (m)) h->closeWindow(); setLookAndFeel (nullptr);
}

// Colours are given to the parts when they are built: when the theme changes all of them are rebuilt
void RafEditor::buildUi()
{
    const Module::Ptr open = editor ? editor->module : nullptr; closeEditor(); guardMeter.reset(); dock.reset(); macroKnobs.clear(); macroHandles.clear(); macroLabels.clear(); masterKnobs.clear(); flows.clear(); laneTabs.clear(); lanes.clear(); splitBar.reset(); strip.reset(); look.applyTheme(); sendLookAndFeelChange(); for (auto* b : { &prev, &next, &undo, &redo }) b->onColour = col::text; padOn.onColour = scopeOn.onColour = col::macro; deltaOn.onColour = col::warn; deltaNote.setColour (TextButton::buttonColourId, col::warn); deltaNote.setColour (TextButton::textColourOffId, col::ink (col::warn)); deltaNote.getProperties().set ("solid", true); themeButton.setButtonText (themes->label());
    for (int i = 0; i < kNumMacros; ++i)
    {
        auto* k = macroKnobs.add (new ParamControl (ui, proc.rack.macros, proc.rack.macros->params[i])); k->accent = col::macro; k->showName = false; addAndMakeVisible (k); addAndMakeVisible (macroHandles.add (new SourceHandle (ui, Rack::macroSourceId (i))));
        auto* l = macroLabels.add (new Label()); l->setFont (uiFont (12.5f, true)); l->setEditable (false, true); l->setJustificationType (Justification::centredLeft); l->setTooltip ("Double-click to rename"); l->onEditorHide = [this] { HostKeys::keepSoon (*this); }; addAndMakeVisible (l);
        l->onTextChange = [this, i, l] { { const ScopedLock sl (proc.rack.modelLock); proc.rack.macroNames[i] = l->getText().trim().isEmpty() ? "Macro " + String (i + 1) : l->getText().trim(); } proc.macroRenamed(); proc.rack.commit(); };
    }
    for (auto* q : proc.rack.master->params) { auto* k = masterKnobs.add (new ParamControl (ui, proc.rack.master, q)); addAndMakeVisible (k); } guardMeter = std::make_unique<GuardMeter> (ui); addAndMakeVisible (*guardMeter); dock = std::make_unique<MonitorDock> (ui); addChildComponent (*dock); dock->sync();
    for (int i = 0; i < kNumLanes; ++i) { addChildComponent (lanes.add (new LaneView (ui, proc.rack.lane (i)))); addChildComponent (laneTabs.add (new LaneTab (ui, proc.rack.lane (i), [this, i] { proc.uiLane = i; sync(); }))); } for (int i = 0; i < kNumLanes - 1; ++i) addChildComponent (flows.add (new FlowLink (ui, i))); addLane.setColour (TextButton::buttonColourId, col::panel.brighter (0.03f)); addLane.setColour (TextButton::textColourOffId, col::dim); splitBar = std::make_unique<SplitBar> (ui); addChildComponent (*splitBar); strip = std::make_unique<ModStrip> (ui); addAndMakeVisible (*strip); if (drawer) drawer->toFront (false); if (open != nullptr) toggleEditor (open.get());
}

void RafEditor::changeListenerCallback (ChangeBroadcaster* b)
{
    if (b == &themes.get()) { closeOverlay(); buildUi(); resized(); } sync();
}

void RafEditor::themeMenu()
{
    PopupMenu m; Component::SafePointer<RafEditor> s (this); const auto cur = themes->getMode(); m.addItem ("Raf Dark", true, cur == ThemeManager::rafDark, [s] { if (s) s->themes->set (ThemeManager::rafDark); }); m.addItem ("Sync FL Theme", true, cur == ThemeManager::syncFl, [s] { if (s) s->themes->set (ThemeManager::syncFl); });
    m.addItem ("Load .flstheme...", true, cur == ThemeManager::fromFile, [s]
    {
        if (! s) return; s->chooser = std::make_unique<FileChooser> ("Choose an FL Studio theme", ThemeManager::flThemeFolder(), "*.flstheme"); s->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [s] (const FileChooser& c) { if (s && c.getResult().existsAsFile()) s->themes->set (ThemeManager::fromFile, c.getResult()); });
    });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (themeButton));
}

//============================================================================== large editor
void RafEditor::closeEditor() { if (! editor) return; editor.reset(); ui.expanded = -1; sync(); }
void RafEditor::toggleEditor (Module* m)
{
    const bool same = editor && editor->module.get() == m; const Module::Ptr keep (m); closeDrawer(); closeEditor(); if (same || m == nullptr) return; if (! (editor = createModuleEditor (ui, m))) return; ui.expanded = m->id; editor->onClose = [this] { MessageManager::callAsync ([s = Component::SafePointer<RafEditor> (this)] { if (s) s->closeEditor(); }); }; addAndMakeVisible (*editor); sync();
}
void GuardMeter::tick() { const float v = std::round (jlimit (0.0f, 12.0f, ui.rack.protectionDb()) * 8) / 8, n = v >= shown ? v : jmax (v, shown - 0.5f); const bool o = ui.rack.protection() != 0; if (o == on && exactlyEqual (n, shown)) return; on = o; shown = o ? n : 0; repaint(); }
void GuardMeter::paint (Graphics& g) { if (! on) return; const auto r = getLocalBounds().toFloat(); g.setColour (col::line); g.fillRoundedRectangle (r, 1.5f); g.setColour (col::warn); g.fillRoundedRectangle (r.withWidth (r.getWidth() * jmin (1.0f, shown / 12)), 1.5f); }

//============================================================================== HostDrawer
HostDrawer::HostDrawer (RafEditor& e, HostedModule::Ptr m) : owner (e), module (std::move (m))
{
    addAndMakeVisible (popup); addAndMakeVisible (close); popup.setButtonText ("Pop-up"); Component::SafePointer<RafEditor> o (&owner);
    close.onClick = [o] { MessageManager::callAsync ([o] { if (o) o->closeDrawer(); }); }; popup.onClick = [o, h = module.get()] { MessageManager::callAsync ([o, hp = HostedModule::Ptr (h)] { if (o) { o->closeDrawer(); hp->showWindow (o.getComponent()); } }); };
}
void HostDrawer::paint (Graphics& g) { g.fillAll (col::bg); auto r = getLocalBounds().toFloat(); g.setColour (col::panel); g.fillRoundedRectangle (r, 6); g.setColour (col::macro); g.drawRoundedRectangle (r.reduced (0.5f), 6, 1); g.setColour (col::text); g.setFont (uiFont (13, true)); g.drawText (module->name, 12, 0, getWidth() - 140, headerH, Justification::centredLeft); }
void HostDrawer::resized()
{
    auto h = getLocalBounds().removeFromTop (headerH).reduced (4, 3); close.setBounds (h.removeFromRight (24)); popup.setBounds (h.removeFromRight (64)); if (auto* e = module->getEmbedded()) { const ScopedValueSetter<bool> sv (laying, true); e->setTopLeftPosition (jmax (0, (getWidth() - e->getWidth()) / 2), headerH + jmax (0, (getHeight() - headerH - pad - e->getHeight()) / 2)); }
}
void HostDrawer::childBoundsChanged (Component* c) { if (! laying && c == module->getEmbedded()) MessageManager::callAsync ([o = Component::SafePointer<RafEditor> (&owner)] { if (o) o->fitDrawer(); }); }

void RafEditor::toggleEmbed (HostedModule* h)
{
    const bool same = drawer && drawer->module.get() == h; closeDrawer(); closeEditor(); if (same || h->inst == nullptr) return; if (ui.compact) { h->showWindow (this); return; }
    beforeDrawer = getLocalBounds(); drawer = std::make_unique<HostDrawer> (*this, h); drawer->setBounds (lanesArea); addAndMakeVisible (*drawer); h->embedInto (*drawer); fitDrawer();
}
void RafEditor::fitDrawer()
{
    if (! drawer) return; auto* e = drawer->module->getEmbedded(); if (e == nullptr) return;
    // If it does not fit, first the window grows, then the drawer covers the modulator strip too; if that is not enough a separate window opens
    auto limit = Rectangle<int> (2600, 1600); if (auto* d = Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds())) limit = { jmin (2600, d->userArea.getWidth() - 40), jmin (1600, d->userArea.getHeight() - 120) };
    const int needW = e->getWidth() + 2 * HostDrawer::pad, needH = e->getHeight() + HostDrawer::headerH + HostDrawer::pad, extraH = needH - lanesArea.getHeight(), w = jmax (getWidth(), needW + 16), hgt = getHeight() + jmax (0, extraH), maxH = jmax (getHeight(), limit.getHeight());
    if (w > jmax (getWidth(), limit.getWidth()) || needH > maxH - (getHeight() - lanesArea.getHeight()) + strip->getHeight() + 6) { auto m = drawer->module; closeDrawer(); m->showWindow (this); return; }
    setSize (w, jmin (hgt, maxH)); resized();
}
void RafEditor::closeDrawer (bool restoreSize)
{
    if (! drawer) return; auto m = drawer->module; m->closeEmbed(); drawer.reset(); if (restoreSize && ! beforeDrawer.isEmpty() && getLocalBounds() != beforeDrawer) setSize (beforeDrawer.getWidth(), beforeDrawer.getHeight()); repaint();
}

void RafEditor::sync()
{
    // Undo may have rebuilt the module: switch to the new one with the same id, otherwise close the editor
    if (editor) if (auto* now = dynamic_cast<Module*> (proc.rack.findNode (editor->module->id)); now != editor->module.get()) { const Module::Ptr next (now != nullptr && now->type == editor->module->type ? now : nullptr); editor.reset(); ui.expanded = -1; if (next != nullptr) { toggleEditor (next.get()); return; } }
    dock->sync(); padOn.setToggleState (proc.showPad, dontSendNotification); scopeOn.setToggleState (proc.showScope, dontSendNotification);
    const bool open = editor != nullptr, multi = proc.rack.getBands() > kMidSide, ms = proc.rack.getBands() == kMidSide; splitBar->setVisible (multi && ! open); splitBar->sync(); modeLanes.setToggleState (! multi && ! ms, dontSendNotification); modeMulti.setToggleState (multi, dontSendNotification); modeMs.setToggleState (ms, dontSendNotification); viewFull.setToggleState (! ui.compact, dontSendNotification); viewCompact.setToggleState (ui.compact, dontSendNotification); const int shown = shownLaneCount(); if (ui.compact) proc.uiLane = jlimit (0, shown - 1, proc.uiLane); for (int i = 0; i < kNumLanes; ++i) { lanes[i]->setVisible (! open && (ui.compact ? i == proc.uiLane : i < shown)); laneTabs[i]->setVisible (! open && ui.compact && i < shown); } for (int i = 0; i < flows.size(); ++i) flows[i]->setVisible (! open && i < shown - 1); addLane.setVisible (! open && shown < kNumLanes); resized();
    for (auto* l : lanes) l->sync(); strip->sync(); for (int i = 0; i < kNumMacros; ++i) if (! macroLabels[i]->isBeingEdited()) macroLabels[i]->setText (proc.rack.macroNames[i], dontSendNotification); preset.setButtonText (proc.rack.presetName); undo.setEnabled (proc.rack.canUndo()); redo.setEnabled (proc.rack.canRedo()); { const int s = proc.rack.activeSlot(); slotA.setToggleState (s == 0, dontSendNotification); slotB.setToggleState (s == 1, dontSendNotification); slotCopy.setButtonText (s == 0 ? "A>B" : "B>A"); } repaint();
}
void RafEditor::timerCallback()
{
    if (getPeer() != nullptr && ! isShowing()) return; if (drawer && drawer->module->getEmbedded() == nullptr) closeDrawer(); themes->poll();
    if (++ownerCheck >= 15) { ownerCheck = 0; for (int i = 0; i < kNumLanes; ++i) for (auto* m : proc.rack.lane (i).modules) if (m->isHosted()) static_cast<HostedModule*> (m)->followOwner(); }
    proc.pullHostParameters(); proc.rack.applyHostSlotsIdle(); ui.tickers.call ([] (Ticker& t) { t.tick(); }); watchDelta(); watchMatch();
    const bool a = mIn.step (proc.rack.inPeak.exchange (0)), b = mOut.step (proc.rack.outPeak.exchange (0)); if (a || b) repaint (meterArea); if (ui.assign != lastAssign) { lastAssign = ui.assign; repaint(); }
}

void RafEditor::resized()
{
    if (strip == nullptr || dock == nullptr) return; if (! switching) { (ui.compact ? proc.uiCompactW : proc.uiWidth) = getWidth(); (ui.compact ? proc.uiCompactH : proc.uiHeight) = getHeight(); }
    auto r = getLocalBounds().reduced (8, 6); auto top = r.removeFromTop (30); auto left = [&] (int w, int pad = 2) { return top.removeFromLeft (w).reduced (0, pad); }; auto right = [&] (int w, int pad = 2) { return top.removeFromRight (w).reduced (0, pad); };
    const bool slim = getWidth() < 1150; const int gapW = slim ? 5 : 9; left (92); undo.setBounds (left (25, 0)); redo.setBounds (left (25, 0)); left (gapW); slotA.setBounds (left (24)); slotB.setBounds (left (24)); left (2); slotCopy.setBounds (left (38)); left (gapW); prev.setBounds (left (20, 0)); preset.setBounds (left (jlimit (118, 220, getWidth() / 7 - 20))); next.setBounds (left (20, 0)); left (2); save.setBounds (left (slim ? 46 : 54)); left (gapW); modeLanes.setBounds (left (slim ? 50 : 56)); modeMulti.setBounds (left (slim ? 68 : 76)); modeMs.setBounds (left (slim ? 62 : 68)); left (gapW); live.setBounds (left (slim ? 36 : 42));
    meterArea = right (getWidth() < 1030 ? 82 : slim ? 112 : 150, 4); right (gapW); viewCompact.setBounds (right (slim ? 66 : 70)); viewFull.setBounds (right (slim ? 40 : 46)); right (gapW); themeButton.setBounds (right (slim ? 92 : 100)); hintArea = top.withTrimmedLeft (12); deltaNote.setBounds (hintArea.getWidth() >= 64 ? hintArea.withTrimmedLeft (jmax (0, hintArea.getWidth() - 150)).reduced (0, 4) : meterArea); if (hintArea.getWidth() < 200) hintArea = meterArea; r.removeFromTop (6);      // in a narrow top bar the hint takes the place of the level meter

    const int mh = ui.compact ? 50 : 60; auto mr = r.removeFromTop (mh); auto ms = mr.removeFromRight (204); for (int i = 0; i < 3; ++i) masterKnobs[i]->setBounds (ms.getX() + 4 + i * 62, ms.getY() + 1, i == 2 ? 74 : 62, mh - 2); { auto c = masterKnobs[2]->getBounds(); match.setBounds (c.removeFromBottom (ui.compact ? 15 : 20).reduced (3, 0)); masterKnobs[2]->setBounds (c.removeFromTop (ui.compact ? 33 : 35)); guardMeter->setBounds (masterKnobs[2]->getBounds().reduced (6, 0).withHeight (ui.compact ? 2 : 3)); guardLive.setBounds (masterKnobs[2]->getBounds().removeFromBottom (12));      /* in place of the PROTECT caption */ }      /* right of Output: Protect at the top, Match below */ mr.removeFromRight (6); toolArea = mr.removeFromRight (26); { auto t = toolArea.withTrimmedTop (1).withTrimmedBottom (1); const int h = t.getHeight() / 3; padOn.setBounds (t.removeFromTop (h)); scopeOn.setBounds (t.removeFromTop (h)); deltaOn.setBounds (t); } mr.removeFromRight (6); const int w = mr.getWidth() / kNumMacros;
    for (int i = 0; i < kNumMacros; ++i) { auto c = Rectangle<int> (mr.getX() + i * w, mr.getY(), w - 5, mh); macroBox[i] = c; macroKnobs[i]->setBounds (c.removeFromLeft (slim ? 46 : 52).reduced (0, 2)); macroHandles[i]->setBounds (c.removeFromBottom (mh / 2).removeFromLeft (26)); macroLabels[i]->setBounds (c.withTrimmedTop (5)); } r.removeFromTop (6);
    const bool docked = dock->any(); dock->setVisible (docked); if (docked && ! ui.compact) { dock->setBounds (r.removeFromTop (MonitorDock::fullH)); r.removeFromTop (6); }

    if (ui.compact) { strip->setBounds (r.removeFromRight (proc.rack.getModulators().isEmpty() ? 84 : jlimit (310, 400, r.getWidth() / 3))); r.removeFromRight (8); if (docked) { dock->setBounds (r.removeFromRight (MonitorDock::slimW)); r.removeFromRight (8); } }
    else { strip->setBounds (r.removeFromBottom (196)); r.removeFromBottom (8); }
    placeOverlay(); lanesArea = r; if (editor) editor->setBounds (r); if (drawer) { auto d = r; if (auto* e = drawer->module->getEmbedded(); e != nullptr && e->getHeight() + HostDrawer::headerH + HostDrawer::pad > r.getHeight()) d.setBottom (strip->getBottom()); drawer->setBounds (d); drawer->resized(); }
    if (splitBar->isVisible()) { splitBar->setBounds (r.removeFromTop (ui.compact ? SplitBar::slimH : SplitBar::barH)); r.removeFromTop (6); }
    if (ui.compact)
    {
        auto t = r.removeFromTop (30); r.removeFromTop (6); const int n = shownLaneCount(), gap = n > 5 ? 16 : 20; if (addLane.isVisible()) { addLane.setBounds (t.removeFromRight (58)); t.removeFromRight (6); }
        const int w = jmin (190, (t.getWidth() - gap * (n - 1)) / n); for (int i = 0; i < n; ++i) { laneTabs[i]->setBounds (t.removeFromLeft (w)); if (i < n - 1) flows[i]->setBounds (t.removeFromLeft (gap)); } for (auto* l : lanes) l->setBounds (r); return;
    }
    if (addLane.isVisible()) { addLane.setBounds (r.removeFromRight (64)); r.removeFromRight (8); } const int n = shownLaneCount(), gap = FlowLink::gapW, lw = (r.getWidth() - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) { lanes[i]->setBounds (r.getX() + i * (lw + gap), r.getY(), lw, r.getHeight()); if (i < n - 1) flows[i]->setBounds (r.getX() + i * (lw + gap) + lw, r.getY(), gap, r.getHeight()); }
}

void RafEditor::paint (Graphics& g)
{
    g.fillAll (col::bg); if (g.getClipBounds().getY() > macroBox[0].getBottom()) return;      // a live screen is refreshing: the top bar stays as it is
    logo.draw (g, { 10, 6, 82, 29 });
    for (int i = 0; i < kNumMacros; ++i) { const auto c = macroBox[i].toFloat(); col::surface (g, c, 6, col::panel); if (ui.assign == Rack::macroSourceId (i)) { g.setColour (col::macro); g.drawRoundedRectangle (c.reduced (0.75f), 6, 1.5f); } }
    col::surface (g, masterKnobs[0]->getBounds().getUnion (masterKnobs[2]->getBounds()).getUnion (match.getBounds().expanded (3, 0)).expanded (3, 1).toFloat(), 6, col::panel); col::surface (g, toolArea.toFloat(), 6, col::panel);

    auto m = meterArea; int k = 0; if (ui.assign < 0 || hintArea != meterArea) for (auto* v : { &mIn, &mOut }) { auto row = m.removeFromTop (meterArea.getHeight() / 2); g.setColour (col::dim); g.setFont (monoFont (9.5f)); g.drawText (k++ == 0 ? "IN" : "OUT", row.removeFromLeft (26), Justification::centredLeft); col::meter (g, row.reduced (0, 2).toFloat(), v->v, false, v->hold); }
    if (ui.assign >= 0) { g.setFont (uiFont (12.5f)); g.setColour (col::source (proc.rack, ui.assign)); g.drawFittedText (proc.rack.sourceName (ui.assign) + ": drag knobs to set the amount, Esc to finish", deltaNote.isVisible() && hintArea != meterArea ? hintArea.withTrimmedRight (156) : hintArea, Justification::centredLeft, 2, 0.7f); }
}
bool RafEditor::keyPressed (const KeyPress& k)
{
    if (editor && ! scrim.isVisible() && editor->shortcut (k)) return true;
    if (k == KeyPress::escapeKey && scrim.isVisible()) { closeOverlay(); return true; } if (k == KeyPress::escapeKey && ui.assign >= 0) { ui.setAssign (ui.assign); return true; } if (k == KeyPress::escapeKey && editor) { closeEditor(); return true; } if (k == KeyPress ('z', ModifierKeys::commandModifier, 0)) { proc.rack.undo(); return true; }
    if (k == KeyPress ('y', ModifierKeys::commandModifier, 0) || k == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)) { proc.rack.redo(); return true; } return false;
}

//============================================================================== patches
void RafEditor::placeOverlay()
{
    const auto area = getLocalBounds().withTrimmedTop (40).reduced (8, 0).withTrimmedBottom (8); if (scrim.isVisible()) scrim.setBounds (getLocalBounds());
    if (browser) browser->setBounds (Rectangle<int> (jmin (area.getWidth(), 940), jmin (area.getHeight(), 520)).withPosition (jmin (preset.getX() - 8, area.getRight() - jmin (area.getWidth(), 940)), area.getY()));
    if (savePanel) savePanel->setTopLeftPosition (jlimit (area.getX(), area.getRight() - savePanel->getWidth(), save.getRight() - savePanel->getWidth() / 2), area.getY());
    if (notice) { const int w = jmin (area.getWidth(), notice->idealWidth()); notice->setBounds (area.getCentreX() - w / 2, area.getBottom() - 34, w, 32); }
}
void RafEditor::closeOverlay() { const bool typed = browser != nullptr || savePanel != nullptr; browser.reset(); savePanel.reset(); scrim.setVisible (false); if (typed) HostKeys::keep (*this); }
static void show (Component& parent, Component& scrim, Component& panel) { scrim.setVisible (true); scrim.toFront (false); parent.addAndMakeVisible (panel); }
void RafEditor::openBrowser()
{
    if (browser) { closeOverlay(); return; } closeOverlay(); closeDrawer(); browser = std::make_unique<PatchBrowser> (ui); auto later = [s = Component::SafePointer<RafEditor> (this)] { MessageManager::callAsync ([s] { if (s) s->closeOverlay(); }); };
    browser->onPick = [this] (const PatchInfo& p) { loadPatch (p); }; browser->onInit = [this] { initPatch(); }; browser->onClose = later; show (*this, scrim, *browser); placeOverlay();
}
void RafEditor::openSave()
{
    if (savePanel) { closeOverlay(); return; } closeOverlay(); closeDrawer(); savePanel = std::make_unique<SavePanel> (ui); auto later = [s = Component::SafePointer<RafEditor> (this)] { MessageManager::callAsync ([s] { if (s) s->closeOverlay(); }); };
    savePanel->onSaved = [this, later] (const PatchInfo& p) { proc.patchKey = PatchLibrary::key (p); later(); }; savePanel->onClose = later; show (*this, scrim, *savePanel); placeOverlay();
}
std::function<void()> RafEditor::afterLoad() { return [s = Component::SafePointer<RafEditor> (this)] { if (s) s->checkMissing(); }; }
void RafEditor::loadPatch (const PatchInfo& p)
{
    closeDrawer(); closeEditor(); String err; const auto old = proc.patchKey; proc.patchKey = PatchLibrary::key (p); if (! patches->load (proc.rack, p, err, afterLoad())) { proc.patchKey = old; ui.error ("Could not load " + p.name, err); }
}
void RafEditor::initPatch() { closeDrawer(); closeEditor(); proc.patchKey = {}; PatchLibrary::init (proc.rack, afterLoad()); }
// Moves within the category and search selected in the browser
void RafEditor::stepPatch (int d)
{
    const auto list = patches->filtered (PatchLibrary::filters()[proc.patchFilter], proc.patchSearch); const int n = (int) list.size(); if (n == 0) return; int cur = -1; for (int i = 0; i < n; ++i) if (PatchLibrary::key (list[(size_t) i]) == proc.patchKey) cur = i;
    loadPatch (list[(size_t) (cur < 0 ? (d > 0 ? 0 : n - 1) : (cur + d + n) % n)]); if (browser) browser->markCurrent();
}
void RafEditor::checkMissing()
{
    notice.reset(); const auto m = PatchLibrary::missing (proc.rack); if (m.isEmpty()) return; notice = std::make_unique<Notice> (ui, m); const Component::SafePointer<RafEditor> s (this); notice->onClose = [s] { MessageManager::callAsync ([s] { if (s) s->notice.reset(); }); };
    notice->onLocate = [s] { if (! s) return; s->chooser = std::make_unique<FileChooser> ("Locate the sample", File::getSpecialLocation (File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3"); s->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [s] (const FileChooser& c) { if (! s || ! c.getResult().existsAsFile()) return; if (! PatchLibrary::locate (s->proc.rack, c.getResult())) s->ui.error ("Could not read the sample", c.getResult().getFileName()); s->checkMissing(); }); };
    addAndMakeVisible (*notice); placeOverlay();
}
