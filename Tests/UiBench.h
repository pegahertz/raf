#pragma once
// Shared tools of the UI tests: mouse, menus and audio through a real window
#include "TestCommon.h"

inline std::vector<std::unique_ptr<PopupMenu::Item>> kept;
inline PopupMenu::Item* itemOf (PopupMenu m, const String& text) { for (PopupMenu::MenuItemIterator it (m, true); it.next();) if (it.getItem().text == text) { kept.push_back (std::make_unique<PopupMenu::Item> (it.getItem())); return kept.back().get(); } return nullptr; }
inline int depth (const PopupMenu& m, bool groups) { int n = 0; for (PopupMenu::MenuItemIterator it (m, false); it.next();) n += (it.getItem().subMenu != nullptr) == groups && ! it.getItem().isSeparator ? 1 : 0; return n; }
struct Desk
{
    RafProcessor& p; std::unique_ptr<AudioProcessorEditor> ed; ComponentPeer* peer; int64 clock = Time::currentTimeMillis();
    explicit Desk (RafProcessor& q) : p (q), ed (q.createEditorAndMakeActive()) { ed->addToDesktop (0); ed->setVisible (true); SetWindowPos ((HWND) ed->getWindowHandle(), HWND_TOPMOST, GetSystemMetrics (SM_XVIRTUALSCREEN) + GetSystemMetrics (SM_CXVIRTUALSCREEN) + 200, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); pump (200); peer = ed->getPeer(); }
    ~Desk() { p.editorBeingDeleted (ed.get()); ed.reset(); }
    RafEditor& raf() { return *dynamic_cast<RafEditor*> (ed.get()); }
    void send (juce::Point<float> q, int mods) { clock += 15; peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, q, ModifierKeys (mods), 0.5f, 0.0f, clock); pump (8); }
    juce::Point<float> at (Component& c, juce::Point<float> q) { return ed->getLocalPoint (&c, q); }
    juce::Point<float> mid (Component& c) { return at (c, c.getLocalBounds().toFloat().getCentre()); }
    void drag (juce::Point<float> a, juce::Point<float> b, int mods = 0) { const int L = ModifierKeys::leftButtonModifier; const auto old = ModifierKeys::currentModifiers; send (a, 0); send (a, L); for (int i = 1; i <= 8; ++i) { ModifierKeys::currentModifiers = ModifierKeys (L | mods); send (a + (b - a) * ((float) i / 8), L); } send (b, 0); ModifierKeys::currentModifiers = old.withoutMouseButtons(); clock += 700; pump (40); }
    void click (juce::Point<float> a) { drag (a, a); pump (40); }
    void twice (juce::Point<float> a) { const int L = ModifierKeys::leftButtonModifier; auto bare = [&] (int mods) { ModifierKeys::currentModifiers = ModifierKeys(); send (a, mods); }; /* an Alt / Ctrl held on the real keyboard must not affect the test */ bare (0); for (int i = 0; i < 2; ++i) { bare (L); bare (0); } clock += 700; pump (40); }
    void wheel (juce::Point<float> a, float d) { send (a, 0); MouseWheelDetails w; w.deltaX = 0; w.deltaY = d; w.isReversed = w.isSmooth = w.isInertial = false; clock += 15; peer->handleMouseWheel (MouseInputSource::InputSourceType::mouse, a, clock, w); pump (30); }
    template <typename T> std::vector<T*> all() { std::vector<T*> v, r; collect (*ed, v); for (auto* x : v) if (x->isShowing()) r.push_back (x); return r; }
    ParamControl* knob (Node* n, const String& id) { for (auto* k : all<ParamControl>()) if (k->node.get() == n && k->param->def.id == id) return k; return nullptr; }
};
inline void play (RafProcessor& p, int blocks, float gain = 1, bool ticks = false) { static double ph = 0; static Random rnd (4); Host h; h.ppq = 1.3; p.setPlayHead (&h); for (int k = 0; k < blocks; ++k) { AudioBuffer<float> b (4, 512); b.clear(); for (int i = 0; i < 512; ++i) { ph += 110.0 / 48000; ph -= std::floor (ph); const float x = gain * (0.3f * (float) (2 * ph - 1) + 0.08f * (rnd.nextFloat() * 2 - 1)); b.setSample (0, i, x); b.setSample (1, i, x * 0.9f); } MidiBuffer m; p.processBlock (b, m); h.advance (512); if (ticks) pump (6); } p.setPlayHead (nullptr); }
