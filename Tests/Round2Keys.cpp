// 2.4: Space plays in FL, Ctrl+Z undoes in Raf; both without an extra click
#include "ProEqView.h"
#include "FakeFl.h"
#include "PatchBrowser.h"
#include <juce_gui_basics/native/juce_WindowsHooks_windows.h>      // The hook set by the VST3 wrapper: the host does not see keys that Raf used

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }

void scenario (bool detached)
{
    const String at = detached ? " (ayri pencere)" : "";
    FakeFl fl (detached); juce::detail::WindowsHooks wrapper; auto p = make(); auto& r = p->rack; auto g = r.addInternal (0, -1, "gain"); auto f = r.addInternal (0, -1, "filter"); auto eqm = r.addInternal (1, -1, "proeq"); r.resetHistory();
    std::unique_ptr<AudioProcessorEditor> own (p->createEditorAndMakeActive()); auto* ed = dynamic_cast<RafEditor*> (own.get()); ed->setTopLeftPosition (0, 0); ed->addToDesktop (0, fl.panel); ed->setVisible (true); pump (200);
    const HWND view = (HWND) ed->getWindowHandle(); auto* peer = ed->getPeer(); check (GetParent (view) == fl.panel, "Raf'in penceresi TVST3Panel'in icinde");
    int64 clock = Time::currentTimeMillis(); auto send = [&] (juce::Point<float> q, int mods) { clock += 15; ModifierKeys::currentModifiers = ModifierKeys (mods); peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, q, ModifierKeys (mods), 0.5f, 0.0f, clock); pump (8); };
    auto click = [&] (juce::Point<float> q, int times = 1) { send (q, 0); for (int i = 0; i < times; ++i) { send (q, ModifierKeys::leftButtonModifier); send (q, 0); } clock += 900; pump (50); };
    auto knob = [&] (Node* n, const String& id) -> ParamControl* { std::vector<ParamControl*> v; collect (*ed, v); for (auto* k : v) if (k->isShowing() && k->node.get() == n && k->param->def.id == id) return k; return nullptr; };
    auto mid = [&] (Component& c) { return ed->getLocalPoint (&c, c.getLocalBounds().toFloat().getCentre()); };
    auto find = [&] (auto* type) { using T = std::remove_pointer_t<decltype (type)>; std::vector<T*> v; collect (*ed, v); for (auto* x : v) if (x->isShowing()) return x; return (T*) nullptr; };
    const int gid = g->id, fid = f->id, eid = eqm->id; auto mod = [&] (int id) { return dynamic_cast<Module*> (r.findNode (id)); }; auto P = [&] { return mod (gid)->find ("gain"); }; auto gain = [&] { return P()->base.load(); };      // undo rebuilds the module

    // After every closing: the focus is in Raf, the first Space plays, the second stops, the first Ctrl+Z undoes exactly one step; FL sees none of it
    int cases = 0; auto both = [&] (const String& what)
    {
        ++cases; check (GetFocus() == view, what + at + ": odak Raf'ta"); check (fl.plays(), what + at + ": ilk Space calar"); check (fl.plays(), what + at + ": ikinci Space durdurur");
        const float a = gain(), b = a > 0.5f ? 0.2f : 0.8f; P()->setBase (b); r.commit(); pump (20); FakeFl::seen.clear();
        FakeFl::with ('Z', true); check (std::abs (gain() - a) < 1.0e-6f && fl.presses() == 0, what + at + ": Ctrl+Z bir adim geri alir, FL gormez (" + String (gain(), 3) + ", " + String (fl.presses()) + ")");
        FakeFl::with ('Y', true); check (std::abs (gain() - b) < 1.0e-6f && fl.presses() == 0, what + at + ": Ctrl+Y"); FakeFl::with ('Z', true); FakeFl::with ('Z', true, true); check (std::abs (gain() - b) < 1.0e-6f && fl.presses() == 0, what + at + ": Ctrl+Shift+Z"); FakeFl::with ('Z', true); check (std::abs (gain() - a) < 1.0e-6f, what + at + ": yine geri");
    };
    // While a text field is open no key goes to the host or to Raf's shortcuts
    auto shut = [&] (const String& what, Component::SafePointer<TextEditor> t)
    {
        check (t != nullptr && t->hasKeyboardFocus (true), what + at + ": yazi alani odakta"); if (t == nullptr) return; const float a = gain(); P()->setBase (a > 0.5f ? 0.2f : 0.8f); r.commit(); const float b = gain(); check (t != nullptr, what + at + ": rack degisince yazi alani acik kalir"); if (t == nullptr) return; t->clear(); pump (10); FakeFl::seen.clear();
        FakeFl::press ('A'); FakeFl::press (VK_SPACE); FakeFl::press ('1'); FakeFl::press ('S'); check (t->getText().length() == 4 && t->getText().containsChar (' '), what + at + ": yazi \"" + t->getText() + "\""); FakeFl::with ('Z', true); FakeFl::with ('Y', true); FakeFl::press (VK_LEFT); FakeFl::press (VK_F5); FakeFl::with ('K', true);
        check (fl.keys() == 0, what + at + ": yazarken FL " + String (fl.keys()) + " tus gordu"); check (std::abs (gain() - b) < 1.0e-6f, what + at + ": yazi alanindaki Ctrl+Z rack'i geri almaz"); P()->setBase (a); r.commit(); pump (10); FakeFl::seen.clear();
    };
    // The closing key is held: its repeats and release do not leak
    auto closing = [&] (UINT vk, const String& what) { FakeFl::seen.clear(); FakeFl::down (vk); FakeFl::down (vk, true); FakeFl::down (vk, true); FakeFl::up (vk); pump (60); check (fl.keys() == 0, what + at + ": kapatan tus sizmaz (" + String (fl.keys()) + ")"); };

    check (knob (mod (gid), "gain") != nullptr, "knob"); auto onGain = [&] { return mid (*knob (mod (gid), "gain")); };
    click (onGain()); both ("tek tik knob");
    { FakeFl::seen.clear(); FakeFl::down (VK_SPACE); for (int i = 0; i < 6; ++i) FakeFl::down (VK_SPACE, true); FakeFl::up (VK_SPACE); const auto s = FakeFl::seen[fl.main]; check (s.downs == 1 && s.ups == 1 && fl.keys() - s.keys == 0, "a held Space reaches FL once" + at + ": " + String (s.downs)); }
    click (onGain(), 2); shut ("deger kutusu", find ((ValueBox*) nullptr)); closing (VK_RETURN, "kutu Enter"); both ("kutu Enter");
    click (onGain(), 2); check (find ((ValueBox*) nullptr) != nullptr, "kutu"); closing (VK_ESCAPE, "kutu Esc"); both ("kutu Esc");
    click (onGain(), 2); click (mid (*knob (mod (fid), "cut"))); check (find ((ValueBox*) nullptr) == nullptr, "disari tik kapatir"); both ("kutu disari tik");
    { click (onGain(), 2); P()->setBase (0.4f); r.commit(); pump (30); r.undo(); pump (80); }      // the UI may be rebuilt while the box is open
    if (find ((ValueBox*) nullptr) != nullptr) closing (VK_ESCAPE, "geri alma"); both ("kutu acikken geri alma");

    std::vector<TextButton*> buttons; collect (*ed, buttons); auto button = [&] (const String& text) -> TextButton* { buttons.clear(); collect (*ed, buttons); for (auto* b : buttons) if (b->isShowing() && b->getButtonText() == text) return b; return nullptr; };
    {   // Effect list
        auto openList = [&] { TextButton* last = nullptr; buttons.clear(); collect (*ed, buttons); for (auto* b : buttons) if (b->isShowing() && b->getButtonText() == "+ FX") last = b; if (last != nullptr) click (mid (*last)); pump (300); return find ((EffectBrowser*) nullptr); };
        auto text = [&] (EffectBrowser* b) -> TextEditor* { if (b == nullptr) return nullptr; std::vector<TextEditor*> v; collect (*b, v); return v.empty() ? nullptr : v.front(); };
        auto* b = openList(); check (b != nullptr, "efekt listesi" + at); shut ("efekt listesi", text (b)); closing (VK_ESCAPE, "liste Esc"); pump (150); check (find ((EffectBrowser*) nullptr) == nullptr, "liste kapandi"); both ("liste Esc");
        b = openList(); if (auto* t = text (b)) { t->setText ("Reverb", true); pump (30); auto count = [&] { int n = 0; for (int i = 0; i < kNumLanes; ++i) n += r.lane (i).modules.size(); return n; }; const int n0 = count(); closing (VK_RETURN, "liste Enter"); pump (150); check (count() == n0 + 1, "Enter efekti ekler"); both ("listeden efekt ekleme"); }
        b = openList(); if (b != nullptr) { click ({ (float) ed->getWidth() * 0.5f, (float) ed->getHeight() - 4 }); pump (200); check (find ((EffectBrowser*) nullptr) == nullptr, "disari tik listeyi kapatir"); both ("liste disari tik"); }
    }
    {   // Patch browser and saving
        auto openPatches = [&] { if (auto* b = button (r.presetName)) click (mid (*b)); pump (200); return find ((PatchBrowser*) nullptr); };
        auto first = [&] (Component* c) -> TextEditor* { if (c == nullptr) return nullptr; std::vector<TextEditor*> v; collect (*c, v); for (auto* t : v) if (t->hasKeyboardFocus (true)) return t; return nullptr; };
        auto* b = openPatches(); check (b != nullptr, "patch listesi" + at); shut ("patch arama", first (b)); closing (VK_ESCAPE, "patch Esc"); pump (150); if (find ((PatchBrowser*) nullptr) != nullptr) { closing (VK_ESCAPE, "patch Esc 2"); pump (150); } check (find ((PatchBrowser*) nullptr) == nullptr, "patch listesi kapandi"); both ("patch listesi Esc");
        b = openPatches(); if (b != nullptr) { click ({ 6, (float) ed->getHeight() - 4 }); pump (200); check (find ((PatchBrowser*) nullptr) == nullptr, "disari tik patch listesini kapatir"); both ("patch listesi disari tik"); }
        if (auto* s = button ("Save")) click (mid (*s)); pump (200); auto* sp = find ((SavePanel*) nullptr); check (sp != nullptr, "kaydetme paneli" + at); shut ("kaydetme adi", first (sp)); closing (VK_ESCAPE, "kaydetme Esc"); pump (150); check (find ((SavePanel*) nullptr) == nullptr, "kaydetme kapandi"); both ("kaydetme Esc");
    }
    {   // Macro name
        auto label = [&] () -> Label* { std::vector<Label*> v; collect (*ed, v); for (auto* l : v) if (l->isShowing() && l->getText() == r.macroNames[1]) return l; return nullptr; };
        auto* l = label(); check (l != nullptr, "macro adi"); if (l != nullptr) { click (mid (*l), 2); pump (50); shut ("macro adi", l->getCurrentTextEditor()); closing (VK_ESCAPE, "macro Esc"); check (! l->isBeingEdited(), "macro adi kapandi"); both ("macro adi Esc"); click (mid (*l), 2); pump (50); if (auto* t = l->getCurrentTextEditor()) t->setText ("Wobble", false); closing (VK_RETURN, "macro Enter"); check (r.macroNames[1] == "Wobble", "macro adi: " + r.macroNames[1]); both ("macro adi Enter"); }
    }
    {   // Pro EQ: S is solo, Esc closes the editor
        auto& q = dynamic_cast<ProEq&> (*r.findNode (eid)); ed->toggleEditor (&q); pump (150); auto* e = dynamic_cast<ProEqEditor*> (ed->getEditor()); check (e != nullptr, "Pro EQ" + at);
        if (e != nullptr) { e->graph.addBand (eq::bell, 1000, 3); r.commit(); pump (60); const auto n = ed->getLocalPoint (&e->graph, e->graph.node (0)); click (n); FakeFl::seen.clear(); FakeFl::press ('S'); check (q.solo == 0 && fl.presses() == 0, "S solo acar, FL gormez"); both ("solo acikken"); FakeFl::press ('S'); check (q.solo == -1, "S solo kapatir"); FakeFl::press (VK_ESCAPE); pump (100); check (ed->getEditor() == nullptr && fl.presses() == 0, "Esc duzenleyiciyi kapatir"); both ("Pro EQ sonrasi"); }
    }
    {   // The user moved to the Piano Roll: keys belong there
        const float a = gain(); P()->setBase (a > 0.5f ? 0.2f : 0.8f); r.commit(); const float b = gain(); SetFocus (fl.roll); pump (30); FakeFl::seen.clear(); FakeFl::with ('Z', true); FakeFl::press (VK_SPACE);
        const auto s = FakeFl::seen[fl.roll]; check (std::abs (gain() - b) < 1.0e-6f && s.keys >= 4 && s.downs == 1 && s.ups == 1 && FakeFl::seen[fl.main].keys == 0, "Piano Roll'da Ctrl+Z ve Space FL'in" + at + ": " + String (s.keys));
        // Moving to another window with the box open does not steal the focus back
        SetFocus (view); click (onGain(), 2); check (find ((ValueBox*) nullptr) != nullptr, "kutu"); SetFocus (fl.roll); pump (120); check (find ((ValueBox*) nullptr) == nullptr && GetFocus() == fl.roll, "kutu kapanir, odak Piano Roll'da kalir" + at);
        FakeFl::seen.clear(); FakeFl::with ('Z', true); check (std::abs (gain() - b) < 1.0e-6f && FakeFl::seen[fl.roll].keys >= 2, "Ctrl+Z FL'in" + at);
        SetFocus (view); pump (30); if (auto* b2 = button (r.presetName)) click (mid (*b2)); pump (150); SetFocus (fl.roll); pump (50); ed->setCompact (! ed->isCompact()); pump (150); check (GetFocus() == fl.roll, "acik pencere kapanirken odak calinmaz" + at); ed->setCompact (! ed->isCompact()); pump (100);
    }
    say ("klavye" + at + ": " + String (cases) + " kapanis yolunda Space + Ctrl+Z birlikte"); p->editorBeingDeleted (own.get()); own.reset(); pump (50);
    FakeFl::seen.clear(); SetFocus (fl.main); FakeFl::press (VK_SPACE); check (FakeFl::seen[fl.main].downs == 1, "arayuz kapaninca kanca sokuldu");
}
}

void flKeys()
{
    scenario (false); scenario (true);

    {   // A host other than FL: Space goes to the parent window (previous behaviour)
        const HWND other = FakeFl::open (L"RafOtherHost", WS_POPUP, nullptr, GetSystemMetrics (SM_XVIRTUALSCREEN) + GetSystemMetrics (SM_CXVIRTUALSCREEN) + 150, 40, 1300, 900); auto p = make(); std::unique_ptr<AudioProcessorEditor> ed (p->createEditorAndMakeActive()); ed->setTopLeftPosition (0, 0); ed->addToDesktop (0, other); ed->setVisible (true); pump (150); SetFocus ((HWND) ed->getWindowHandle()); pump (30);
        FakeFl::seen.clear(); FakeFl::press (VK_SPACE); check (FakeFl::seen[other].downs == 1 && FakeFl::seen[other].ups == 1, "baska host: Space ust pencerede " + String (FakeFl::seen[other].downs)); p->editorBeingDeleted (ed.get()); ed.reset(); DestroyWindow (other);
    }
    {   // Two Rafs at once: when one closes the keyboard of the other keeps working
        FakeFl fl; auto a = make(), b = make(); auto ed = [&] (RafProcessor& p) { std::unique_ptr<AudioProcessorEditor> e (p.createEditorAndMakeActive()); e->setTopLeftPosition (0, 0); e->addToDesktop (0, fl.panel); e->setVisible (true); pump (120); return e; }; auto ea = ed (*a), eb = ed (*b);
        for (auto* e : { ea.get(), eb.get() }) { SetFocus ((HWND) e->getWindowHandle()); pump (30); check (fl.plays(), "iki Raf: Space tam bir kez calar"); } b->editorBeingDeleted (eb.get()); eb.reset(); pump (50); SetFocus ((HWND) ea->getWindowHandle()); pump (30); check (fl.plays(), "kalan Raf'in klavyesi surer"); a->editorBeingDeleted (ea.get()); ea.reset();
    }
}