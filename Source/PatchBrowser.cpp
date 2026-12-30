#include "PatchBrowser.h"

using namespace juce;

static void frame (Graphics& g, Rectangle<int> r) { g.fillAll (col::panel); g.setColour (col::macro.withAlpha (0.55f)); g.drawRect (r, 1); }

//============================================================================== PatchBrowser
PatchBrowser::PatchBrowser (Ui& u) : ui (u)
{
    setOpaque (true); setWantsKeyboardFocus (true); lib->refresh();
    for (auto* c : std::initializer_list<Component*> { &search, &list, &init, &folder, &close }) addAndMakeVisible (c);
    search.setFont (uiFont (14)); search.setTextToShowWhenEmpty ("Search patches", col::dim); search.setText (ui.proc.patchSearch, false); search.setIndents (8, 6); search.addKeyListener (this);
    search.onTextChange = [this] { ui.proc.patchSearch = search.getText(); reload(); }; search.onEscapeKey = [this] { if (onClose) onClose(); }; search.onReturnKey = [this] { if (pendingRow >= 0) timerCallback(); if (onClose) onClose(); };
    list.setModel (this); list.setRowHeight (30); list.setColour (ListBox::backgroundColourId, col::panel); list.getViewport()->setScrollBarThickness (9); list.setWantsKeyboardFocus (false);
    init.setButtonText ("Init"); init.setTooltip ("Reset to a clean, empty rack"); init.onClick = [this] { if (onInit) onInit(); markCurrent(); };
    folder.setButtonText ("Open folder"); folder.setTooltip ("Show the patch folder in Explorer"); folder.onClick = [this] { lib->userFolder().createDirectory(); lib->userFolder().revealToUser(); }; close.onClick = [this] { if (onClose) onClose(); };
    for (int i = 0; i < PatchLibrary::filters().size(); ++i) { auto* t = tabs.add (new Tab (*this, i)); t->onClick = [this, i] { setFilter (i); }; addAndMakeVisible (t); }
    reload();
}
void PatchBrowser::parentHierarchyChanged() { if (isShowing()) search.grabKeyboardFocus(); }
void PatchBrowser::setFilter (int i) { ui.proc.patchFilter = i; reload(); }
void PatchBrowser::reload()
{
    pendingRow = confirmRow = -1; stopTimer(); shown = lib->filtered (filter(), ui.proc.patchSearch); for (auto* t : tabs) { t->count = (int) lib->filtered (PatchLibrary::filters()[t->index], {}).size(); t->repaint(); }
    current = -1; markCurrent(); list.updateContent(); repaint();
}
void PatchBrowser::markCurrent()
{
    current = -1; for (int i = 0; i < (int) shown.size(); ++i) if (PatchLibrary::key (shown[(size_t) i]) == ui.proc.patchKey) current = i;
    if (current >= 0) list.scrollToEnsureRowIsOnscreen (current); list.updateContent(); for (int i = 0; i < getNumRows(); ++i) if (auto* c = list.getComponentForRowNumber (i)) c->repaint();
}
int PatchBrowser::rowOf (const String& n) const { for (int i = 0; i < (int) shown.size(); ++i) if (shown[(size_t) i].name == n) return i; return -1; }
void PatchBrowser::pick (int row) { if (! isPositiveAndBelow (row, getNumRows())) return; pendingRow = confirmRow = -1; stopTimer(); const auto p = shown[(size_t) row]; if (onPick) onPick (p); markCurrent(); }

// Arrow keys: the selection moves at once, but patches are not loaded one by one while a key is held
void PatchBrowser::step (int d) { const int n = getNumRows(); if (n == 0) return; const int from = pendingRow >= 0 ? pendingRow : current; pendingRow = from < 0 ? (d > 0 ? 0 : n - 1) : jlimit (0, n - 1, from + d); list.scrollToEnsureRowIsOnscreen (pendingRow); for (int i = 0; i < n; ++i) if (auto* c = list.getComponentForRowNumber (i)) c->repaint(); startTimer (90); }
void PatchBrowser::timerCallback() { stopTimer(); if (pendingRow >= 0 && pendingRow != current) pick (pendingRow); else pendingRow = -1; }
bool PatchBrowser::keyPressed (const KeyPress& k, Component*) { if (k == KeyPress::upKey) { step (-1); return true; } if (k == KeyPress::downKey) { step (1); return true; } if (k == KeyPress::pageUpKey) { step (-8); return true; } if (k == KeyPress::pageDownKey) { step (8); return true; } return false; }
bool PatchBrowser::keyPressed (const KeyPress& k) { if (k == KeyPress::escapeKey || k == KeyPress::returnKey) { if (pendingRow >= 0) timerCallback(); if (onClose) onClose(); return true; } return keyPressed (k, this); }

void PatchBrowser::paint (Graphics& g)
{
    frame (g, getLocalBounds()); g.setColour (col::line.withAlpha (0.6f)); g.fillRect (172, 8, 1, getHeight() - 16);
    if (problem.isNotEmpty()) { g.setColour (col::warn); g.setFont (uiFont (12)); g.drawFittedText (problem, getLocalBounds().withTrimmedLeft (184).removeFromBottom (22).withTrimmedRight (10), Justification::centredLeft, 1); }
    if (! shown.empty()) return; g.setColour (col::dim); g.setFont (uiFont (13.5f)); const auto f = filter();
    g.drawFittedText (ui.proc.patchSearch.isNotEmpty() ? "No patch matches the search" : f == "Favorites" ? "Click the star next to a patch to keep it here" : f == "User" ? "Your saved patches appear here" : "Nothing here yet", list.getBounds().reduced (20, 10), Justification::centredTop, 2);
}
void PatchBrowser::resized()
{
    auto r = getLocalBounds().reduced (8); auto left = r.removeFromLeft (158); r.removeFromLeft (14); const int th = jlimit (22, 30, left.getHeight() / tabs.size()); for (auto* t : tabs) t->setBounds (left.removeFromTop (th).withTrimmedBottom (2));
    auto top = r.removeFromTop (28); close.setBounds (top.removeFromRight (26)); top.removeFromRight (4); folder.setBounds (top.removeFromRight (86)); top.removeFromRight (6); init.setBounds (top.removeFromRight (52)); top.removeFromRight (8); search.setBounds (top); r.removeFromTop (6); if (problem.isNotEmpty()) r.removeFromBottom (18); list.setBounds (r);
}

void PatchBrowser::Tab::paintButton (Graphics& g, bool over, bool)
{
    const bool on = owner.ui.proc.patchFilter == index; const auto r = getLocalBounds().toFloat(); if (on || over) { g.setColour (on ? col::cardHi : col::card); g.fillRoundedRectangle (r, 4); } if (on) { g.setColour (col::macro); g.fillRoundedRectangle (r.withWidth (3).reduced (0, 5), 1.5f); }
    g.setColour (on ? col::text : col::text.withAlpha (0.75f)); g.setFont (uiFont (13, on)); g.drawText (PatchLibrary::filters()[index], 11, 0, getWidth() - 44, getHeight(), Justification::centredLeft); g.setColour (col::dim); g.setFont (monoFont (10)); g.drawText (String (count), 0, 0, getWidth() - 9, getHeight(), Justification::centredRight);
}

Component* PatchBrowser::refreshComponentForRow (int row, bool, Component* old) { auto* r = static_cast<Row*> (old); if (r == nullptr) r = new Row (*this); r->update (row); return r; }

PatchBrowser::Row::Row (PatchBrowser& b) : owner (b) { setRepaintsOnMouseActivity (true); for (auto* t : { &rename, &remove }) addChildComponent (t); }
void PatchBrowser::Row::update (int r)
{
    if (r != row) edit.reset(); row = r; const bool ok = isPositiveAndBelow (row, owner.getNumRows()), asking = ok && owner.confirmRow == row, user = ok && ! owner.shown[(size_t) row].factory; const Component::SafePointer<Row> self (this);
    rename.setVisible (user && edit == nullptr); remove.setVisible (user && edit == nullptr); rename.setButtonText (asking ? "Cancel" : "Rename"); remove.setButtonText (asking ? "Yes, delete" : "Delete"); remove.setColour (TextButton::textColourOffId, asking ? col::warn : col::dim); rename.setColour (TextButton::textColourOffId, asking ? col::text : col::dim); remove.setTooltip ("Moves the patch to the Recycle Bin");
    rename.onClick = [self] { if (! self) return; auto& o = self->owner; if (o.confirmRow == self->row) { o.confirmRow = -1; o.list.updateContent(); o.repaint(); } else self->startRename(); };
    remove.onClick = [self]
    {
        if (! self) return; auto& o = self->owner; if (o.confirmRow != self->row) { o.confirmRow = self->row; o.list.updateContent(); for (int i = 0; i < o.getNumRows(); ++i) if (auto* c = o.list.getComponentForRowNumber (i)) c->repaint(); return; }
        MessageManager::callAsync ([b = Component::SafePointer<PatchBrowser> (&o), p = o.shown[(size_t) self->row]] { if (! b) return; b->problem = b->lib->remove (p) ? String() : "Could not delete the patch"; b->resized(); b->reload(); });
    };
    resized(); repaint();
}
void PatchBrowser::Row::resized() { auto t = tools().reduced (2, 4); rename.setBounds (t.removeFromLeft (52)); t.removeFromLeft (3); remove.setBounds (t); if (edit) edit->setBounds (34, 3, jmin (300, getWidth() - 44), getHeight() - 6); }
void PatchBrowser::Row::startRename()
{
    edit = std::make_unique<TextEditor>(); addAndMakeVisible (*edit); edit->setFont (uiFont (13.5f)); edit->setText (owner.shown[(size_t) row].name, false); edit->selectAll(); update (row); edit->grabKeyboardFocus(); const Component::SafePointer<Row> self (this);
    auto end = [self] (bool save)
    {
        MessageManager::callAsync ([self, save] { if (! self || self->edit == nullptr) return; const auto n = self->edit->getText(); self->edit.reset(); auto& o = self->owner; const auto p = o.shown[(size_t) self->row]; o.problem = {}; if (save && n.trim() != p.name) { PatchInfo q; if (o.lib->rename (p, n, o.problem, &q)) { if (PatchLibrary::key (p) == o.ui.proc.patchKey) { o.ui.proc.patchKey = PatchLibrary::key (q); o.ui.rack.presetName = q.name; o.ui.rack.sendChangeMessage(); } } } o.resized(); o.reload(); o.search.grabKeyboardFocus(); });
    };
    edit->onReturnKey = [end] { end (true); }; edit->onEscapeKey = [end] { end (false); }; edit->onFocusLost = [end] { end (true); };
}
void PatchBrowser::Row::paint (Graphics& g)
{
    if (! isPositiveAndBelow (row, owner.getNumRows())) return; const auto& p = owner.shown[(size_t) row]; const auto r = getLocalBounds().toFloat().reduced (1); const bool cur = owner.pendingRow >= 0 ? owner.pendingRow == row : owner.current == row, over = isMouseOver (true), fav = owner.lib->isFavorite (p), asking = owner.confirmRow == row;
    if (cur || over) { g.setColour (cur ? col::cardHi : col::card); g.fillRoundedRectangle (r, 4); } if (cur) { g.setColour (col::macro.withAlpha (0.8f)); g.drawRoundedRectangle (r.reduced (0.5f), 4, 1); }
    { Path s; s.addStar (star().toFloat().getCentre(), 5, 3.1f, 6.8f); if (fav) { g.setColour (col::macro); g.fillPath (s); } else { g.setColour (over ? col::text.withAlpha (0.7f) : col::track); g.strokePath (s, PathStrokeType (1.1f)); } }
    if (edit != nullptr) return; const int right = p.factory ? 118 : 130, w = getWidth() - 34 - right; g.setColour (asking ? col::warn : col::text); g.setFont (uiFont (13.5f, true)); const auto name = asking ? "Delete \"" + p.name + "\"?" : p.name; const int nw = jmin (w, asking ? w : jmax (170, roundToInt (GlyphArrangement::getStringWidth (g.getCurrentFont(), name)) + 14)); g.drawFittedText (name, 34, 0, nw - 8, getHeight(), Justification::centredLeft, 1, 0.8f);
    if (! asking && w - nw > 60) { g.setColour (col::dim); g.setFont (uiFont (12)); g.drawText (p.description, 34 + nw, 0, w - nw - 8, getHeight(), Justification::centredLeft, true); }
    if (p.factory) { g.setColour (col::dim.withAlpha (0.8f)); g.setFont (monoFont (9.5f)); g.drawFittedText (p.category.toUpperCase(), getWidth() - right, 0, right - 10, getHeight(), Justification::centredRight, 1, 0.7f); }
}
void PatchBrowser::Row::mouseUp (const MouseEvent& e)
{
    if (! isPositiveAndBelow (row, owner.getNumRows()) || ! e.mouseWasClicked() || edit != nullptr) return; const auto p = owner.shown[(size_t) row]; if (star().contains (e.getPosition())) { owner.lib->setFavorite (p, ! owner.lib->isFavorite (p)); const Component::SafePointer<PatchBrowser> b (&owner); MessageManager::callAsync ([b] { if (b) b->reload(); }); return; }
    if (e.mods.isPopupMenu()) return; owner.pick (row);
}

//============================================================================== SavePanel
SavePanel::SavePanel (Ui& u) : ui (u)
{
    String about; setOpaque (true); const auto key = ui.proc.patchKey; for (auto& p : lib->all()) if (PatchLibrary::key (p) == key && p.name == ui.rack.presetName) { category = p.category; about = p.description; }
    if (! PatchLibrary::categories().contains (category)) category = PatchLibrary::categories()[0]; for (auto* c : std::initializer_list<Component*> { &name, &description, &save, &cancel }) addAndMakeVisible (c);
    for (auto* e : { &name, &description }) { e->setFont (uiFont (14)); e->setIndents (8, 6); e->onReturnKey = [this] { go(); }; e->onEscapeKey = [this] { if (onClose) onClose(); }; } name.setInputRestrictions (60); description.setInputRestrictions (160); name.setText (ui.rack.presetName == "Init" ? String() : ui.rack.presetName, false); name.setTextToShowWhenEmpty ("Patch name", col::dim); description.setText (about, false); description.moveCaretToTop (false); description.setTextToShowWhenEmpty ("Short description (optional)", col::dim); name.selectAll();
    name.onTextChange = [this] { problem = {}; update(); }; for (auto& c : PatchLibrary::categories()) { auto* b = cats.add (new TextButton (c)); b->onClick = [this, c] { category = c; update(); }; addAndMakeVisible (b); }
    addChildComponent (copy); copy.setVisible (PatchLibrary::usesSamples (ui.rack)); copy.setButtonText ("Copy the sample into Raf's own folder"); copy.setToggleState (true, dontSendNotification); copy.setColour (ToggleButton::textColourId, col::text); copy.setColour (ToggleButton::tickColourId, col::macro); copy.setColour (ToggleButton::tickDisabledColourId, col::dim);
    cancel.setButtonText ("Cancel"); cancel.onClick = [this] { if (onClose) onClose(); }; save.onClick = [this] { go(); }; update(); setSize (440, copy.isVisible() ? 256 : 228);
}
void SavePanel::update()
{
    for (int i = 0; i < cats.size(); ++i) cats[i]->setToggleState (PatchLibrary::categories()[i] == category, dontSendNotification); const auto f = PatchLibrary::fileFor (name.getText(), category); const bool exists = f != File() && f.existsAsFile(); save.setButtonText (exists ? "Replace" : "Save patch"); save.setEnabled (f != File()); if (exists && problem.isEmpty()) problem = "A patch with this name exists in this category"; repaint();
}
void SavePanel::go() { if (! save.isEnabled()) return; PatchInfo p; problem = {}; if (lib->save (ui.rack, name.getText(), category, description.getText(), copy.isVisible() && copy.getToggleState(), problem, &p)) { if (onSaved) onSaved (p); } else repaint(); }
void SavePanel::paint (Graphics& g) { frame (g, getLocalBounds()); g.setColour (col::text); g.setFont (uiFont (15, true)); g.drawText ("Save patch", 14, 8, 200, 24, Justification::centredLeft); if (problem.isNotEmpty()) { g.setColour (col::warn); g.setFont (uiFont (12)); g.drawFittedText (problem, 14, getHeight() - 40, getWidth() - 220, 28, Justification::centredLeft, 2); } }
void SavePanel::resized()
{
    auto r = getLocalBounds().reduced (14, 10); r.removeFromTop (28); name.setBounds (r.removeFromTop (28)); r.removeFromTop (8); for (int row = 0; row < 2; ++row) { auto line = r.removeFromTop (26); const int w = (line.getWidth() - 12) / 3; for (int i = 0; i < 3; ++i) { cats[row * 3 + i]->setBounds (line.removeFromLeft (w)); line.removeFromLeft (6); } r.removeFromTop (6); }
    r.removeFromTop (2); description.setBounds (r.removeFromTop (28)); if (copy.isVisible()) { r.removeFromTop (6); copy.setBounds (r.removeFromTop (24)); } auto b = r.removeFromBottom (28); save.setBounds (b.removeFromRight (104)); b.removeFromRight (8); cancel.setBounds (b.removeFromRight (76));
}

//============================================================================== Notice
Notice::Notice (Ui&, const StringArray& l) : text (l[0] + (l.size() > 1 ? "  (+" + String (l.size() - 1) + " more)" : String()))
{
    setOpaque (true); addAndMakeVisible (close); close.onClick = [this] { if (onClose) onClose(); }; locate.setButtonText ("Locate..."); locate.onClick = [this] { if (onLocate) onLocate(); }; if (l[0].startsWith ("Sample")) addAndMakeVisible (locate); else addChildComponent (locate);
}
int Notice::idealWidth() const { return roundToInt (GlyphArrangement::getStringWidth (uiFont (13), text)) + 60 + (locate.isVisible() ? 84 : 0); }
void Notice::paint (Graphics& g) { g.fillAll (col::cardHi); g.setColour (col::warn.withAlpha (0.8f)); g.drawRect (getLocalBounds(), 1); g.fillRect (0, 0, 4, getHeight()); g.setColour (col::text); g.setFont (uiFont (13)); g.drawFittedText (text, 14, 0, getWidth() - 48 - (locate.isVisible() ? 80 : 0), getHeight(), Justification::centredLeft, 1, 0.7f); }
void Notice::resized() { auto r = getLocalBounds().reduced (4); close.setBounds (r.removeFromRight (24)); if (locate.isVisible()) locate.setBounds (r.removeFromRight (76)); }
