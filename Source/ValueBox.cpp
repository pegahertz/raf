#include "ValueBox.h"
#include "UiCommon.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <bitset>

static HWND viewOf (juce::Component& c) { auto* peer = c.getPeer(); return peer != nullptr ? (HWND) peer->getNativeHandle() : nullptr; }

static bool isClass (HWND h, const wchar_t* name)
{
    wchar_t text[64] {};
    return GetClassNameW (h, text, 63) > 0 && lstrcmpW (text, name) == 0;
}

// Parent of a child window, owner of a top-level one
static HWND above (HWND h)
{
    const bool child = (GetWindowLongW (h, GWL_STYLE) & WS_CHILD) != 0;
    const HWND up = child ? GetAncestor (h, GA_PARENT) : GetWindow (h, GW_OWNER);
    return up == GetDesktopWindow() ? nullptr : up;
}

//============================================================================== transport window
// Measured in FL Studio 2026: view > TVST3Panel > TWrapperSynthPanel > TVectorSheet > TPluginForm > TWPControl > TFruityLoopsMainForm.
// Of these only TPluginForm and TFruityLoopsMainForm start playback on Space.
static constexpr const wchar_t *flMainForm = L"TFruityLoopsMainForm", *flPluginForm = L"TPluginForm";

void* HostKeys::transport (void* v)
{
    const HWND view = (HWND) v;
    HWND pluginForm = nullptr;

    int depth = 0;
    for (HWND h = above (view); h != nullptr && depth < 32; h = above (h), ++depth)
    {
        if (isClass (h, flMainForm)) return h;
        if (pluginForm == nullptr && isClass (h, flPluginForm)) pluginForm = h;
    }

    // The plugin window may be detached from FL: the main form is still on the same thread
    HWND form = nullptr;
    EnumThreadWindows (GetCurrentThreadId(), [] (HWND h, LPARAM out) -> BOOL
    {
        if (! isClass (h, flMainForm)) return TRUE;
        *reinterpret_cast<HWND*> (out) = h;
        return FALSE;
    }, (LPARAM) &form);

    if (form != nullptr) return form;
    if (pluginForm != nullptr) return pluginForm;
    return above (view);
}

void HostKeys::keep (juce::Component& raf)
{
    const HWND view = viewOf (raf);
    if (view == nullptr || GetFocus() != view) return;                                          // the user is in another window

    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if (focused == nullptr || (focused != &raf && ! raf.isParentOf (focused))) raf.grabKeyboardFocus();
}

//============================================================================== keyboard guard
struct KeyGuard::Impl : private juce::FocusChangeListener
{
    HWND view = nullptr;                                // window of the value box
    std::function<void()> outside;

    static inline int users = 0;
    static inline HHOOK hook = nullptr;
    static inline Impl* box = nullptr;                  // only one value box can be open at a time
    static inline std::bitset<512> held;                // keys pressed while in a text field (scan code): their releases and repeats do not reach the host either
    static inline HWND spaceTarget = nullptr;           // Space is down: its release goes to the same window

    Impl()
    {
        ++users;
        toFront();
        juce::Desktop::getInstance().addFocusChangeListener (this);
    }

    ~Impl() override
    {
        juce::Desktop::getInstance().removeFocusChangeListener (this);
        if (box == this) box = nullptr;
        if (--users > 0) return;

        if (hook != nullptr) UnhookWindowsHookEx (hook);
        hook = nullptr; held.reset(); spaceTarget = nullptr;
    }

    // The hook set last runs first. JUCE's own hook takes the keys of text fields but leaks the release of the closing key to the host
    static void toFront()
    {
        if (hook != nullptr) UnhookWindowsHookEx (hook);
        hook = SetWindowsHookExW (WH_GETMESSAGE, proc, nullptr, GetCurrentThreadId());
    }

    void globalFocusChanged (juce::Component* c) override
    {
        if (dynamic_cast<juce::TextEditor*> (c) != nullptr) toFront();
    }

    static bool isMouseDown (UINT m)
    {
        return m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN
            || m == WM_NCLBUTTONDOWN || m == WM_NCRBUTTONDOWN || m == WM_POINTERDOWN || m == WM_NCPOINTERDOWN;
    }

    // window of Raf's focused text field
    static HWND textView()
    {
        auto* text = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent());
        return text != nullptr ? viewOf (*text) : nullptr;
    }

    static bool isRaf (HWND h)
    {
        for (int i = 0; i < juce::ComponentPeer::getNumPeers(); ++i)
            if (auto* peer = juce::ComponentPeer::getPeer (i); peer != nullptr && (HWND) peer->getNativeHandle() == h) return true;
        return false;
    }

    static bool plainKey() { return GetKeyState (VK_CONTROL) >= 0 && GetKeyState (VK_MENU) >= 0 && GetKeyState (VK_SHIFT) >= 0; }
    static void deliver (const MSG& m) { MSG copy = m; TranslateMessage (&copy); DispatchMessageW (&copy); }

    // true: the message was ours, the host will not see it
    static bool take (const MSG& m)
    {
        if (isMouseDown (m.message))
        {
            if (box != nullptr && m.hwnd != box->view && box->outside) box->outside();           // the click reaches its place and the box closes
            return false;
        }
        if (m.message < WM_KEYFIRST || m.message > WM_SYSDEADCHAR) return false;

        const HWND text = textView();
        const bool typing = text != nullptr && m.hwnd == text;
        if (text != nullptr && m.hwnd == GetParent (text)) return true;                          // an unused key that JUCE passed on to the parent window

        const auto code = (size_t) ((m.lParam >> 16) & 0x1ff);
        const bool repeat = (m.lParam & (1 << 30)) != 0;

        switch (m.message)
        {
            case WM_KEYDOWN:
                if (typing)
                {
                    if (! repeat) held.set (code);
                    deliver (m);
                    return true;
                }
                if (repeat && held[code]) return true;                                           // the Enter that closed the box is still held
                held.reset (code);

                if (m.wParam != VK_SPACE || ! plainKey() || ! isRaf (m.hwnd)) return false;
                if (repeat) return true;                                                         // a held Space is one press: playback must not flicker
                spaceTarget = (HWND) HostKeys::transport (m.hwnd);
                if (spaceTarget == nullptr) return false;
                PostMessageW (spaceTarget, m.message, m.wParam, m.lParam);
                return true;

            case WM_CHAR:
            case WM_DEADCHAR:
                if (typing) { deliver (m); return true; }
                return held[code];

            case WM_KEYUP:
            case WM_SYSKEYUP:
                if (held[code])
                {
                    held.reset (code);
                    if (m.wParam == VK_SHIFT || m.wParam == VK_CONTROL || m.wParam == VK_MENU) deliver (m);
                    return true;
                }
                if (m.wParam == VK_SPACE && spaceTarget != nullptr)
                {
                    const HWND target = std::exchange (spaceTarget, nullptr);
                    if (m.hwnd == target) return false;
                    PostMessageW (target, m.message, m.wParam, m.lParam);
                    return true;
                }
                return false;

            default: return false;
        }
    }

    static LRESULT CALLBACK proc (int code, WPARAM removed, LPARAM lp)
    {
        auto& m = *reinterpret_cast<MSG*> (lp);
        if (code == HC_ACTION && removed == PM_REMOVE && take (m)) m.message = WM_NULL;
        return CallNextHookEx (nullptr, code, removed, lp);
    }
};

KeyGuard::KeyGuard() : impl (std::make_unique<Impl>()) {}
KeyGuard::~KeyGuard() = default;

void KeyGuard::begin (juce::Component& c, std::function<void()> clickedOutside)
{
    impl->view = viewOf (c);
    if (impl->view == nullptr) return;
    impl->outside = std::move (clickedOutside);
    Impl::box = impl.get();
    Impl::toFront();
}

void KeyGuard::end()
{
    if (Impl::box == impl.get()) Impl::box = nullptr;
    impl->outside = nullptr;
}

#else
void* HostKeys::transport (void*) { return nullptr; }
void HostKeys::keep (juce::Component& raf) { if (raf.isShowing()) raf.grabKeyboardFocus(); }
struct KeyGuard::Impl {};
KeyGuard::KeyGuard() = default;
KeyGuard::~KeyGuard() = default;
void KeyGuard::begin (juce::Component&, std::function<void()>) {}
void KeyGuard::end() {}
#endif

void HostKeys::keepSoon (juce::Component& c)
{
    juce::MessageManager::callAsync ([s = juce::Component::SafePointer<juce::Component> (&c)] { if (s != nullptr) keep (*s); });
}

//==============================================================================
ValueBox::ValueBox (KeyGuard& k, const juce::String& current) : keys (k)
{
    setFont (monoFont (12.0f));
    setJustification (juce::Justification::centred);
    setBorder (juce::BorderSize<int> (1));
    setIndents (3, 2);
    setInputRestrictions (24);
    setPopupMenuEnabled (false);                // a menu would take the focus and close the box; Ctrl+C / Ctrl+V work
    setText (current, false);
    onTextChange = [this]
    {
        const bool ok = isValid == nullptr || isValid (getText());
        setColour (focusedOutlineColourId, ok ? col::macro : col::warn);
        repaint();
    };
}

// The knob may be deleted while the box is open (patch loaded, effect removed): shortcuts must still return to the UI
ValueBox::~ValueBox()
{
    if (closed) return;
    closed = true;
    keys.end();
    if (auto* parent = getParentComponent()) HostKeys::keepSoon (*parent);
}

void ValueBox::open()
{
    keys.begin (*this, [s = SafePointer<ValueBox> (this)]
    {
        juce::MessageManager::callAsync ([s] { if (s != nullptr) s->close (false, s->hasKeyboardFocus (false)); });
    });
    selectAll();
    grabKeyboardFocus();
}

bool ValueBox::keyPressed (const juce::KeyPress& k)
{
    if (k.isKeyCode (juce::KeyPress::returnKey))      close (true, true);
    else if (k.isKeyCode (juce::KeyPress::escapeKey)) close (false, true);
    else                                              TextEditor::keyPressed (k);
    return true;                                // "s" or Ctrl+Z must not trigger the shortcuts of the UI below
}

void ValueBox::focusLost (FocusChangeType cause)
{
    TextEditor::focusLost (cause);
    close (false, false);
}

void ValueBox::close (bool accepted, bool now)
{
    if (closed) return;
    closed = true;

    auto* parent = getParentComponent();
    if (now && parent != nullptr) parent->grabKeyboardFocus();
    setVisible (false);
    keys.end();
    if (parent != nullptr) { if (now) HostKeys::keep (*parent); else HostKeys::keepSoon (*parent); }
    if (onClose) onClose (accepted);
}
