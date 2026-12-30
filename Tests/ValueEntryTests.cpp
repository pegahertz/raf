// Typing a value into a knob: reading the text, behaviour of the box, protecting the keyboard from the host
#include "ValueText.h"
#include "ProEqView.h"
#include "FakeFl.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }
String shown (const ParamDef& d, const String& typed) { const auto n = d.read (typed); return n ? d.text (*n) : String ("-"); }

// A host that swallows keyboard messages before they reach the window (the worst case of FL's own message loop)
struct GreedyHost
{
    HWND view; int eaten = 0;

    void run (int ms)
    {
        const auto end = Time::getMillisecondCounter() + (uint32) ms;
        while (Time::getMillisecondCounter() < end)
        {
            MSG m;
            while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE))
            {
                if (m.message == WM_KEYDOWN || m.message == WM_KEYUP || m.message == WM_CHAR) { ++eaten; continue; }
                TranslateMessage (&m); DispatchMessageW (&m);
            }
            Thread::sleep (1);
        }
    }

    static LPARAM flags (UINT vk, bool up, bool repeat = false) { return (LPARAM) (1u | (MapVirtualKeyW (vk, MAPVK_VK_TO_VSC) << 16) | (up ? 0xC0000000u : repeat ? 0x40000000u : 0u)); }
    void down (UINT vk, bool repeat = false) { PostMessageW (view, WM_KEYDOWN, vk, flags (vk, false, repeat)); run (12); }
    void up (UINT vk)   { PostMessageW (view, WM_KEYUP, vk, flags (vk, true)); run (6); }
    void press (UINT vk) { down (vk); up (vk); }

    // Types a character with the key of the user's keyboard layout (including Shift / AltGr)
    void type (const String& text)
    {
        for (auto t = text.getCharPointer(); ! t.isEmpty();)
        {
            const SHORT k = VkKeyScanW ((WCHAR) t.getAndAdvance()); BYTE state[256] {}, clean[256] {};
            if (k == -1) { check (false, "klavye duzeninde olmayan karakter: " + text); return; }
            if (k & 0x100) state[VK_SHIFT] = 0x80;
            if (k & 0x200) state[VK_CONTROL] = 0x80;
            if (k & 0x400) state[VK_MENU] = 0x80;
            SetKeyboardState (state); press ((UINT) (k & 0xff)); SetKeyboardState (clean);
        }
    }
};
}

//============================================================================== text -> value
void valueText()
{
    auto freq = P::log ("f", "Freq", 20, 20000, 1000, "Hz"), rate = P::log ("r", "Rate", 0.02f, 60, 1, "Hz"), ms = P::log ("t", "Time", 1, 3000, 100, "ms");
    auto db = P::lin ("g", "Gain", -30, 30, 0, "dB"), floor = P::lin ("o", "Out", -60, 12, 0, "dB"), pct = P::pct ("m", "Mix", 0.5f), bip = P::bip ("b", "Pan", 0), semi = P::lin ("s", "Semi", -24, 24, 0, "st"), ratio = P::lin ("q", "Ratio", 1, 30, 4, ":1"), q = P::log ("q", "Q", 0.1f, 40, 1);
    struct Row { const ParamDef& d; const char *typed, *want; };
    const Row rows[] {
        { freq, "1.5k", "1.50 kHz" }, { freq, "1500", "1.50 kHz" }, { freq, "1,5 kHz", "1.50 kHz" }, { freq, "1500 Hz", "1.50 kHz" }, { freq, "1.500,5", "1.50 kHz" }, { freq, " 250hz ", "250 Hz" },
        { freq, "A4", "440 Hz" }, { freq, "a4", "440 Hz" }, { freq, "F#2", "92.5 Hz" }, { freq, "Gb2", "92.5 Hz" }, { freq, "C4", "262 Hz" }, { freq, "B5 +21c", "1000 Hz" }, { freq, "bb3", "233 Hz" }, { freq, "b3", "247 Hz" }, { freq, "A-1", "20.0 Hz" },
        { freq, "99999", "20.00 kHz" }, { freq, "0", "20.0 Hz" }, { freq, "-5", "20.0 Hz" }, { freq, "abc", "-" }, { freq, "", "-" }, { freq, "H4", "-" }, { freq, "A", "-" }, { freq, "1e4", "-" }, { freq, "-6 dB", "-" }, { freq, "45%", "-" }, { freq, "12 ms", "-" }, { freq, "1.5kk", "-" }, { freq, "--5", "-" }, { freq, ".", "-" },
        { rate, "2", "2.00 Hz" }, { rate, "0.5hz", "0.50 Hz" }, { rate, "A4", "-" },
        { db, "-6", "-6.0 dB" }, { db, "-6 dB", "-6.0 dB" }, { db, "+3db", "3.0 dB" }, { db, "\xe2\x88\x92" "4,5", "-4.5 dB" }, { db, "-99", "-30.0 dB" }, { db, "6k", "-" }, { floor, "-inf", "-inf" }, { floor, "100", "12 dB" },
        { pct, "45%", "45%" }, { pct, "45", "45%" }, { pct, "%45", "45%" }, { pct, "12 %", "12%" }, { pct, "250", "100%" }, { pct, "-10", "0%" }, { pct, "5 ms", "-" }, { bip, "-30%", "-30%" },
        { ms, "250 ms", "250 ms" }, { ms, "250", "250 ms" }, { ms, "1.5 s", "1.50 s" }, { ms, "9 s", "3.00 s" }, { ms, "2 Hz", "-" },
        { semi, "-7", "-7.0 st" }, { semi, "5 st", "5.0 st" }, { semi, "3 semitones", "3.0 st" }, { semi, "5 s", "-" }, { ratio, "8:1", "8.0 :1" }, { ratio, "8", "8.0 :1" }, { q, "0.7", "0.7" }, { q, "3x", "-" } };
    for (auto& r : rows) { const auto got = shown (r.d, String::fromUTF8 (r.typed)); check (got == r.want, r.d.name + " <- \"" + String::fromUTF8 (r.typed) + "\": " + got + " (beklenen " + r.want + ")"); }

    // Every value shown on screen must be accepted when typed back: all effects and modulators, in both Sync states
    int n = 0, bad = 0; StringArray failed;
    auto round = [&] (Node& node)
    {
        for (auto* p : node.params)
        {
            if (p->def.scale == Scale::choice) continue;
            for (float at : { 0.0f, 0.1f, 0.37f, 0.5f, 0.83f, 1.0f })
            {
                const auto text = p->def.text (at); const auto back = p->def.read (text); ++n;
                if (! back || p->def.text (*back) != text) { ++bad; failed.add (node.type + "." + p->def.id + " \"" + text + "\" -> " + (back ? p->def.text (*back) : String ("okunamadi"))); }
                if (! p->def.isDiscrete() && p->def.read ("zzz")) { ++bad; failed.add (node.type + "." + p->def.id + ": anlamsiz metin kabul edildi"); }
            }
        }
    };
    for (auto& i : getModuleRegistry()) round (*createInternalModule (i.type));
    for (auto& i : getModulatorRegistry()) { auto p = make(); auto m = p->rack.addModulator (i.type); round (*m); if (auto* s = m->find ("sync")) { s->setBase (s->base < 0.5f ? 1.0f : 0.0f); round (*m); } }
    std::cout << "gosterilen deger geri yazildi: " << n - bad << " / " << n << std::endl; for (int i = 0; i < jmin (12, failed.size()); ++i) std::cout << "  " << failed[i] << std::endl; check (bad == 0, "gidis donus: " + String (bad) + " hata");

    // A parameter that makes its own text: screens that always show kHz, without a unit, with names, and reversed
    auto made = [] (std::function<String (float)> f) { ParamDef d; d.name = "VST3"; d.textFn = std::move (f); return d; };
    const auto khz = made ([] (float x) { return String (0.02f * std::pow (1000.0f, x), 2) + " kHz"; }), bare = made ([] (float x) { return String (roundToInt (x * 200 - 100)); }), named = made ([] (float x) { return String (x < 0.33f ? "Saw" : x < 0.66f ? "Low Pass 24" : "Off"); }), down = made ([] (float x) { return String (12 - 72 * x, 1) + " dB"; });
    check (shown (khz, "1.5") == "1.50 kHz" && shown (khz, "1500 Hz") == "1.50 kHz" && shown (khz, "99 khz") == "20.00 kHz", "hep kHz: " + shown (khz, "1.5") + " " + shown (khz, "1500 Hz")); check (shown (bare, "-37") == "-37" && shown (bare, "500") == "100" && shown (bare, "45%") == "45" && shown (bare, "x") == "-", "birimsiz " + shown (bare, "-37"));
    check (shown (named, "saw") == "Saw" && shown (named, "low pass 24") == "Low Pass 24" && shown (named, "square") == "-", "adli " + shown (named, "low pass 24")); check (shown (down, "-6") == "-6.0 dB" && shown (down, "50") == "12.0 dB" && shown (down, "3 Hz") == "-", "ters yonlu " + shown (down, "-6"));
}

//============================================================================== real window, mouse and keyboard messages
void valueUi (const String& shots)
{
    {   // Comparison: without Raf's keyboard guard the same host lets no key reach the text box. So the test really measures the protection
        TextEditor plain; plain.setSize (80, 22); plain.setTopLeftPosition (Desktop::getInstance().getDisplays().getTotalBounds (false).getRight() + 200, 40); plain.addToDesktop (0); plain.setVisible (true); plain.grabKeyboardFocus(); pump (30); GreedyHost bare { (HWND) plain.getWindowHandle() }; check (plain.hasKeyboardFocus (false), "korumasiz kutu odakta"); bare.type ("-6.5"); check (plain.isEmpty() && bare.eaten >= 8, "korumasiz kutu: host " + String (bare.eaten) + " mesaj yuttu, yazi \"" + plain.getText() + "\"");
    }
    auto p = make(); auto& r = p->rack; auto f = r.addInternal (0, -1, "filter"); auto g = r.addInternal (0, -1, "gain"); auto gt = r.addInternal (1, -1, "gate"); auto eqm = r.addInternal (2, -1, "proeq"); auto env = r.addModulator ("env"); r.resetHistory(); Desk d (*p); const HWND view = (HWND) d.ed->getWindowHandle(); GreedyHost host { view }; auto within = [] (float a, float b, float tol) { return std::abs (a - b) <= tol; };
    auto value = [] (Node& n, const char* id) { auto* q = n.find (id); return q->def.toValue (q->base); };
    auto box = [&] () -> ValueBox* { auto v = d.all<ValueBox>(); return v.empty() ? nullptr : v.front(); };
    auto open = [&] (Node* n, const char* id) { auto* k = d.knob (n, id); check (k != nullptr, String ("knob ") + id); if (k != nullptr) d.twice (d.mid (*k)); return box() != nullptr; };
    auto enter = [&] (Node* n, const char* id, const String& text) { const bool ok = open (n, id); check (ok, String (id) + ": cift tik kutuyu acar"); if (! ok) return; host.type (text); host.press (VK_RETURN); host.run (40); check (box() == nullptr, String (id) + ": Enter kapatir"); };
    auto steps = [&] { int n = 0; while (r.canUndo()) { r.undo(); ++n; } for (int i = 0; i < n; ++i) r.redo(); pump (30); return n; };

    //------------------------------------------------------------ double-click no longer resets, Alt + click does
    const float before = value (*f, "cut"); ModifierKeys::currentModifiers = ModifierKeys (ModifierKeys::altModifier); check (open (f.get(), "cut"), "cift tik"); if (auto* b = box()) { check (within (value (*f, "cut"), before, 0.01f) && b->getText() == f->find ("cut")->def.text (f->find ("cut")->base) && b->getHighlightedText() == b->getText(), "deger durur, yazi secili: " + b->getText()); check (b->hasKeyboardFocus (false) && GetFocus() == view, "odak kutuda"); }
    host.press (VK_ESCAPE); host.run (40); check (box() == nullptr && within (value (*f, "cut"), before, 0.01f) && steps() == 0, "Esc: hicbir sey degismez"); check (GetFocus() == view && dynamic_cast<RafEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr, "Esc sonrasi odak kutudan onceki yerde");
    enter (f.get(), "cut", "1.5k"); check (within (value (*f, "cut"), 1500, 1), "1.5k -> " + String (value (*f, "cut"))); check (steps() == 1, "tek geri alma adimi"); r.undo(); pump (30); check (within (value (*f, "cut"), before, 0.01f), "geri al"); r.redo(); pump (30); check (within (value (*f, "cut"), 1500, 1), "yinele");
    { auto* k = d.knob (f.get(), "cut"); const auto at = d.mid (*k); const auto old = ModifierKeys::currentModifiers; const int L = ModifierKeys::leftButtonModifier, A = ModifierKeys::altModifier; const int n0 = steps(); d.send (at, 0); for (int i = 0; i < 2; ++i) { ModifierKeys::currentModifiers = ModifierKeys (A); d.send (at, L | A); d.send (at, A); } ModifierKeys::currentModifiers = old.withoutMouseButtons(); d.clock += 700; pump (40); check (within (f->find ("cut")->base, f->find ("cut")->defaultNorm(), 1.0e-5f) && box() == nullptr, "Alt + tik (cift de olsa) varsayilana doner, kutu acmaz"); check (steps() == n0 + 1, "sifirlama tek adim"); }
    { auto pm = d.knob (f.get(), "cut")->buildMenu(); auto *a = itemOf (pm, "Enter value..."), *b = itemOf (pm, "Reset to default"); check (a && b && a->shortcutKeyDescription == "Double-click" && b->shortcutKeyDescription == "Alt+Click", "sag tik menusu"); f->find ("cut")->setValue (3000); r.commit(); if (b) b->action(); pump (30); check (within (f->find ("cut")->base, f->find ("cut")->defaultNorm(), 1.0e-5f), "menuden sifirla"); }

    //------------------------------------------------------------ units, invalid and out-of-range entries
    enter (g.get(), "gain", "-6"); check (within (value (*g, "gain"), -6, 0.01f), "-6 -> " + String (value (*g, "gain"))); enter (g.get(), "gain", "3,5 dB"); check (within (value (*g, "gain"), 3.5f, 0.01f), "virgul ve bosluk"); enter (gt.get(), "hold", "250 ms"); check (within (value (*gt, "hold"), 250, 0.5f), "250 ms -> " + String (value (*gt, "hold")));
    const int n1 = steps(); enter (g.get(), "gain", "abc"); check (within (value (*g, "gain"), 3.5f, 0.01f) && steps() == n1, "gecersiz: eski deger, adim yok"); enter (g.get(), "gain", "999"); check (within (g->find ("gain")->base, 1, 1.0e-6f), "sinira cekildi " + String (value (*g, "gain"))); if (open (g.get(), "gain")) { host.press (VK_RETURN); host.run (40); } check (steps() == n1 + 1, "degistirmeden Enter: adim yok");
    enter (env.get(), "att", "1,5 s"); check (env->find ("att")->def.text (env->find ("att")->base) == "1.50s", "Envelope: " + env->find ("att")->def.text (env->find ("att")->base)); enter (r.macros.get(), "m1", "45%"); check (within (r.macros->params[0]->base, 0.45f, 1.0e-5f), "Macro 45%"); check (within (p->getParameters()[0]->getValue(), 0.45f, 1.0e-4f), "FL'in gordugu Macro 1: " + String (p->getParameters()[0]->getValue(), 3));

    //------------------------------------------------------------ notes in Pro EQ; letters in the box do not trigger shortcuts
    auto& q = dynamic_cast<ProEq&> (*eqm); d.raf().toggleEditor (&q); pump (120); if (auto* e = dynamic_cast<ProEqEditor*> (d.raf().getEditor())) { e->graph.addBand (eq::bell, 1000, 3); r.commit(); pump (80); enter (&q, "b1_freq", "F#2"); check (within (q.base (0, ProEq::freq), 92.5f, 0.1f), "F#2 -> " + String (q.base (0, ProEq::freq))); enter (&q, "b1_freq", "A4"); check (within (q.base (0, ProEq::freq), 440, 0.2f), "A4 -> " + String (q.base (0, ProEq::freq))); if (open (&q, "b1_freq")) { host.type ("s"); check (q.solo == -1 && box() != nullptr && box()->getText() == "s", "S yaziya gider, solo acilmaz"); host.press (VK_ESCAPE); host.run (40); } check (d.raf().getEditor() != nullptr, "Esc yalnizca kutuyu kapatir"); d.raf().toggleEditor (&q); pump (80); }
    else check (false, "Pro EQ duzenleyicisi");

    //------------------------------------------------------------ the host cannot swallow the keys; once the box closes they all belong to the host again
    {   // Every text field inside Raf is protected; it does not have to register
        TextEditor plain; d.ed->addAndMakeVisible (plain); plain.setBounds (20, 20, 80, 22); plain.grabKeyboardFocus(); pump (30); check (plain.hasKeyboardFocus (false), "yazi alani odakta"); host.eaten = 0; host.type ("-6.5"); check (plain.getText() == "-6.5" && host.eaten == 0, "Raf'taki yazi alani: host " + String (host.eaten) + " mesaj yuttu, yazi \"" + plain.getText() + "\"");
    }
    {
        check (open (g.get(), "gain"), "kutu"); host.eaten = 0; host.type ("-12.75 "); host.press (VK_BACK); host.press (VK_BACK); host.press (VK_NUMPAD5); host.press (VK_LEFT); host.press (VK_DELETE); host.press (VK_SPACE); check (host.eaten == 0 && box() != nullptr && box()->getText().trim() == "-12.7", "yazarken host " + String (host.eaten) + " tus gordu, kutuda \"" + (box() ? box()->getText() : String()) + "\"");
        host.down (VK_RETURN); host.run (40); host.down (VK_RETURN, true); host.down (VK_RETURN, true); host.up (VK_RETURN); check (box() == nullptr && host.eaten == 0 && within (value (*g, "gain"), -12.7f, 0.01f), "Enter, tekrari ve birakilmasi host'a sizmaz: " + String (host.eaten) + ", deger " + String (value (*g, "gain")));
        host.eaten = 0; host.press (VK_SPACE); host.press ('5'); check (host.eaten >= 4, "kapandiktan sonra Space ve 5 host'a gider: " + String (host.eaten) + " mesaj"); check (GetFocus() == view, "Windows odagi Raf penceresinde (kutudan onceki gibi)");
    }
    {   // Before the box the focus was in another window of the host: when the box closes it stays in Raf and Ctrl+Z works at once
        const HWND other = CreateWindowExW (WS_EX_TOOLWINDOW, L"STATIC", L"host", WS_POPUP, GetSystemMetrics (SM_XVIRTUALSCREEN) + GetSystemMetrics (SM_CXVIRTUALSCREEN) + 100, 900, 50, 50, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr); ShowWindow (other, SW_SHOWNOACTIVATE);
        auto viaMenu = [&] { SetFocus (other); pump (30); auto pm = d.knob (g.get(), "gain")->buildMenu(); if (auto* i = itemOf (pm, "Enter value...")) i->action(); pump (40); return box() != nullptr && GetFocus() == view; };
        check (viaMenu(), "menuden acilir, odagi alir"); host.type ("2"); host.press (VK_RETURN); host.run (40); check (GetFocus() == view && within (value (*g, "gain"), 2, 0.01f), "Enter: odak Raf'ta kalir"); check (viaMenu(), "basili Enter"); host.eaten = 0; host.type ("2"); host.down (VK_RETURN); host.run (40); host.view = other; host.down (VK_RETURN, true); host.down (VK_RETURN, true); host.up (VK_RETURN); check (GetFocus() == view && host.eaten == 0, "basili kalan Enter host penceresine sizmaz: " + String (host.eaten)); host.press (VK_RETURN); check (host.eaten >= 2, "yeni Enter host'undur: " + String (host.eaten)); host.view = view;
        check (viaMenu(), "yeniden"); host.press (VK_ESCAPE); host.run (40); check (GetFocus() == view, "Esc: odak Raf'ta kalir");
        // A click elsewhere in the host cancels; the click reaches its place
        check (viaMenu(), "yeniden 2"); host.type ("9"); PostMessageW (other, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM (5, 5)); PostMessageW (other, WM_LBUTTONUP, 0, MAKELPARAM (5, 5)); host.run (60); check (box() == nullptr && within (value (*g, "gain"), 2, 0.01f), "host'a tiklama iptal eder"); DestroyWindow (other); SetFocus (view); pump (30);
    }

    //------------------------------------------------------------ ways to cancel, and sudden deletion
    check (open (g.get(), "gain"), "kutu"); host.type ("7"); d.click (d.mid (*d.knob (f.get(), "res"))); check (box() == nullptr && within (value (*g, "gain"), 2, 0.01f), "baska knob'a tiklama iptal eder"); check (open (g.get(), "gain"), "kutu"); host.type ("7"); d.click ({ (float) d.ed->getWidth() * 0.5f, (float) d.ed->getHeight() - 3 }); check (box() == nullptr && within (value (*g, "gain"), 2, 0.01f), "bosluga tiklama iptal eder");
    { const int n = steps(); auto* k = d.knob (g.get(), "gain"); const auto a = d.mid (*k); const int L = ModifierKeys::leftButtonModifier; d.send (a, 0); d.send (a, L); d.send (a.translated (0, -2), L); d.send (a.translated (0, -2), 0); d.send (a, L); d.send (a, 0); d.clock += 700; pump (40); check (box() != nullptr && within (value (*g, "gain"), 2, 0.001f) && steps() == n, "titrek cift tik degeri oynatmaz: " + String (value (*g, "gain"), 3)); host.press (VK_ESCAPE); host.run (40); }
    {   // If automation plays while the knob is held without dragging, letting go does not pull the value back
        auto* k = d.knob (g.get(), "gain"); auto* q = g->find ("gain"); const auto a = d.mid (*k); d.send (a, 0); d.send (a, ModifierKeys::leftButtonModifier); q->setBase (0.77f); d.send (a, 0); d.clock += 700; pump (40); check (within (q->base, 0.77f, 1.0e-5f), "tik, otomasyonu geri cekmez: " + String (q->base)); q->setValue (2); r.commit();
    }
    if (shots.isNotEmpty())
    {
        auto save = [&] (const String& name) { const auto im = d.ed->createComponentSnapshot ({ 0, 100, 420, 260 }, true, 2.0f); File out = File (shots).getChildFile (name + ".png"); out.getParentDirectory().createDirectory(); out.deleteFile(); FileOutputStream os (out); PNGImageFormat().writeImageToStream (im, os); };
        if (box() == nullptr) open (g.get(), "gain"); host.press (VK_ESCAPE); host.run (40); open (f.get(), "cut"); save ("deger-acik"); host.type ("1.5q"); save ("deger-gecersiz"); host.press (VK_ESCAPE); host.run (40);
    }
    if (box() == nullptr) open (g.get(), "gain"); r.removeModule (g->id); r.commit(); pump (120); check (box() == nullptr, "efekt silinince kutu da gider"); host.eaten = 0; host.press (VK_SPACE); check (host.eaten >= 2, "silinince tuslar host'a doner"); check (open (f.get(), "res"), "pencere kutu acikken kapaniyor");
}

//============================================================================== the same scenario with the built Raf.vst3
void valueVst (const String& path)
{
    SharedResourcePointer<PluginHost> ph; OwnedArray<PluginDescription> found; ph->formats.getFormat (0)->findAllTypesForFile (found, path); check (! found.isEmpty(), "Raf.vst3: " + path); if (found.isEmpty()) return;
    String err; auto in = ph->formats.createPluginInstance (*found[0], 48000, 256, err); check (in != nullptr, err); if (in == nullptr) return; auto* macro = in->getParameters()[0]; check (macro->getName (64).startsWith ("Macro 1"), "ilk parametre " + macro->getName (64));
    FakeFl fl; std::unique_ptr<AudioProcessorEditor> ed (in->createEditorIfNeeded()); check (ed != nullptr, "arayuz"); if (ed == nullptr) return; ed->setTopLeftPosition (0, 0); ed->addToDesktop (0, fl.panel); ed->setVisible (true); pump (500);
    const HWND view = deepest ((HWND) ed->getWindowHandle()); GreedyHost host { view }; RECT rc {}; GetClientRect (view, &rc); check (view != (HWND) ed->getWindowHandle() && rc.right > 900, "Raf'in penceresi, genislik " + String ((int) rc.right));
    // Knob of Macro 1: at (34, 73) when the UI is 1240 wide
    auto twice = [&] { const LPARAM at = MAKELPARAM (34, 73); PostMessageW (view, WM_MOUSEMOVE, 0, at); for (int i = 0; i < 2; ++i) { PostMessageW (view, WM_LBUTTONDOWN, MK_LBUTTON, at); PostMessageW (view, WM_LBUTTONUP, 0, at); } pump (150); };
    auto put = [&] (const String& text, UINT last) { twice(); host.eaten = 0; host.type (text); host.press (last); host.run (150); return host.eaten; };
    const float first = macro->getValue(); int eaten = put ("45%", VK_RETURN); check (std::abs (macro->getValue() - 0.45f) < 0.002f && eaten == 0, "VST3: 45% -> " + String (macro->getValue(), 3) + " (once " + String (first, 3) + "), host'un yuttugu " + String (eaten)); say ("gercek VST3, Macro 1: " + String (first, 3) + " -> \"45%\" -> " + String (macro->getValue(), 3) + ", host'un yuttugu tus mesaji " + String (eaten));
    // The built plugin inside FL's window chain: in every case the first Space plays, the second stops, Ctrl+Z / Ctrl+Y belong to Raf
    auto tick = [&] (int x, int y) { const LPARAM at = MAKELPARAM (x, y); PostMessageW (view, WM_MOUSEMOVE, 0, at); PostMessageW (view, WM_LBUTTONDOWN, MK_LBUTTON, at); PostMessageW (view, WM_LBUTTONUP, 0, at); pump (600); };
    auto both = [&] (const String& what)
    {
        check (GetFocus() == view, "VST3 " + what + ": odak Raf'ta"); check (fl.plays() && fl.plays(), "VST3 " + what + ": Space calar ve durdurur"); FakeFl::seen.clear();
        FakeFl::with ('Z', true); check (std::abs (macro->getValue() - first) < 0.002f && fl.keys() == 0, "VST3 " + what + ": Ctrl+Z geri alir, FL gormez: " + String (macro->getValue(), 3)); FakeFl::with ('Y', true); check (std::abs (macro->getValue() - 0.45f) < 0.002f && fl.keys() == 0, "VST3 " + what + ": Ctrl+Y yineler: " + String (macro->getValue(), 3));
    };
    both ("Enter"); twice(); FakeFl::seen.clear(); FakeFl::press (VK_SPACE); FakeFl::press ('S'); FakeFl::with ('Z', true); check (fl.keys() == 0 && std::abs (macro->getValue() - 0.45f) < 0.002f, "VST3 kutu acikken FL " + String (fl.keys()) + " tus gordu"); FakeFl::press ('3'); FakeFl::down (VK_ESCAPE); FakeFl::down (VK_ESCAPE, true); FakeFl::up (VK_ESCAPE); check (fl.keys() == 0, "VST3 Esc sizmaz: " + String (fl.keys())); both ("Esc");
    twice(); host.type ("30"); tick (620, 640); check (std::abs (macro->getValue() - 0.45f) < 0.002f, "bosluga tik iptal eder"); both ("disari tik"); tick (34, 73); both ("tek tik knob"); SetFocus (fl.roll); pump (30); FakeFl::seen.clear(); FakeFl::with ('Z', true); check (std::abs (macro->getValue() - 0.45f) < 0.002f && FakeFl::seen[fl.roll].keys >= 2, "VST3 Piano Roll'da Ctrl+Z FL'in"); SetFocus (view); pump (30);
    say ("VST3, FL pencere zinciri: Space + Ctrl+Z birlikte (Enter / Esc / disari tik / tek tik knob)");
    eaten = put ("80", VK_ESCAPE); check (std::abs (macro->getValue() - 0.45f) < 0.002f && eaten == 0, "Esc: " + String (macro->getValue(), 3)); put ("abc", VK_RETURN); check (std::abs (macro->getValue() - 0.45f) < 0.002f, "gecersiz: " + String (macro->getValue(), 3)); put ("400", VK_RETURN); check (std::abs (macro->getValue() - 1) < 0.002f, "sinir: " + String (macro->getValue(), 3));
    // Alt + click is not tested here: JUCE reads Alt from the physical keyboard (GetAsyncKeyState); valueui tests it at UI level
    check (GetFocus() == view && fl.plays(), "kapaninca Space calar"); twice(); ed.reset(); pump (100); in.reset(); pump (100);      // closing with the box open: the hook has to be removed along with the plugin
    PostMessageW (nullptr, WM_NULL, 0, 0); pump (60); check (true, "kapatma temiz");
}

//============================================================================== knobs of loaded VST3s
void valueHosted (const String& filter)
{
    SharedResourcePointer<PluginHost> ph; auto p = make(); String err; HostedModule::Ptr h; for (auto& x : ph->entries()) if ((x.vendor + "/" + x.name).containsIgnoreCase (filter)) { auto d = HostedModule::describe (x.path, err); if (! d.empty()) h = dynamic_cast<HostedModule*> (p->rack.addHosted (0, -1, d[0], err).get()); break; } check (h != nullptr, "plugin " + err); if (h == nullptr) return;
    int n = 0, ok = 0; StringArray failed; double slowest = 0; for (auto* q : h->params) { if (! q->exposed && q->def.name != "Mix") continue; for (float at : { 0.2f, 0.5f, 0.9f }) { const auto text = q->def.text (at); const double t0 = Time::getMillisecondCounterHiRes(); const auto back = q->def.read (text); slowest = jmax (slowest, Time::getMillisecondCounterHiRes() - t0); ++n; if (back && q->def.text (*back) == text) ++ok; else failed.add (q->def.name + " \"" + text + "\" -> " + (back ? q->def.text (*back) : String ("okunamadi"))); } }
    say (h->name + ": gosterilen deger geri yazildi " + String (ok) + "/" + String (n) + ", en yavas okuma " + String (slowest, 2) + " ms"); for (auto& s : failed) say ("  " + s); check (n > 0 && ok == n, h->name + " gidis donus");
}
