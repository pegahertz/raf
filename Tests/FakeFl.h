#pragma once
// FL Studio's window chain: class names and behaviour measured in the real FL 2026. Only the main form and the plugin form turn Space
// into playback; the panels in between swallow it silently
#include "UiBench.h"
#include <map>
#include <set>

// JUCE reads Ctrl and Shift from the physical keyboard. To avoid sending keys to the user's desktop, only the GetAsyncKeyState / GetKeyState
// imports of the modules in this process are replaced: keys pressed by the test are seen, the real keyboard is not
struct FakeKeys
{
    static inline std::set<int> down; static inline HWND front = nullptr;      // front: the window the process believes is in front. JUCE's pop-up boxes close themselves when the program is not in front
    static HWND WINAPI foreground() { return front; }
    static SHORT WINAPI state (int vk) { for (int k : down) if (k == vk || (k == VK_CONTROL && vk == VK_LCONTROL) || (k == VK_SHIFT && vk == VK_LSHIFT)) return (SHORT) 0x8000; return 0; }
    static void into (HMODULE m)
    {
        auto* base = (BYTE*) m; if (base == nullptr) return; auto* nt = (IMAGE_NT_HEADERS*) (base + ((IMAGE_DOS_HEADER*) base)->e_lfanew); const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (dir.VirtualAddress == 0) return;
        const FARPROC real[] { GetProcAddress (GetModuleHandleW (L"user32.dll"), "GetAsyncKeyState"), GetProcAddress (GetModuleHandleW (L"user32.dll"), "GetKeyState"), GetProcAddress (GetModuleHandleW (L"user32.dll"), "GetForegroundWindow") };
        for (auto* d = (IMAGE_IMPORT_DESCRIPTOR*) (base + dir.VirtualAddress); d->Name != 0; ++d) for (auto* t = (IMAGE_THUNK_DATA*) (base + d->FirstThunk); t->u1.Function != 0; ++t) for (auto r : real) if ((FARPROC) t->u1.Function == r) { DWORD old; VirtualProtect (&t->u1.Function, sizeof (void*), PAGE_READWRITE, &old); t->u1.Function = r == real[2] ? (ULONGLONG) &foreground : (ULONGLONG) &state; VirtualProtect (&t->u1.Function, sizeof (void*), old, &old); }
    }
};

struct FakeFl
{
    struct Seen { int downs = 0, ups = 0, keys = 0, presses = 0; };
    static inline std::map<HWND, Seen> seen;
    HWND main = nullptr, form = nullptr, panel = nullptr, roll = nullptr;

    static LRESULT CALLBACK proc (HWND h, UINT m, WPARAM w, LPARAM l)
    {
        if (m == WM_KEYDOWN || m == WM_KEYUP || m == WM_CHAR)
        {
            auto& s = seen[h]; ++s.keys; if (m == WM_KEYDOWN) ++s.presses;
            if (w == VK_SPACE && m == WM_KEYDOWN) ++s.downs;
            if (w == VK_SPACE && m == WM_KEYUP) ++s.ups;
        }
        return DefWindowProcW (h, m, w, l);
    }
    static HWND open (const wchar_t* cls, DWORD style, HWND parent, int x, int y, int w, int h)
    {
        WNDCLASSW c {}; c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW (nullptr); c.lpszClassName = cls; RegisterClassW (&c);
        const HWND r = CreateWindowExW (WS_EX_TOOLWINDOW, cls, cls, style | WS_CLIPCHILDREN, x, y, w, h, parent, nullptr, c.hInstance, nullptr); ShowWindow (r, SW_SHOWNOACTIVATE); return r;
    }

    // detached: the plugin window is detached from FL's main window
    explicit FakeFl (bool detached = false)
    {
        const int x = GetSystemMetrics (SM_XVIRTUALSCREEN) + GetSystemMetrics (SM_CXVIRTUALSCREEN) + 150; seen.clear(); FakeKeys::into (GetModuleHandleW (nullptr)); FakeKeys::into (GetModuleHandleW (L"Raf.vst3"));
        main = open (L"TFruityLoopsMainForm", WS_POPUP, nullptr, x, 40, 1500, 1000); roll = open (L"TEventEditForm", WS_CHILD, main, 1300, 0, 190, 200);
        FakeKeys::front = main; form = detached ? open (L"TPluginForm", WS_POPUP, nullptr, x + 40, 60, 1300, 950) : open (L"TPluginForm", WS_CHILD, main, 0, 0, 1290, 950);
        panel = open (L"TVST3Panel", WS_CHILD, open (L"TWrapperSynthPanel", WS_CHILD, form, 0, 0, 1290, 950), 0, 0, 1290, 950);
    }
    ~FakeFl() { DestroyWindow (form); DestroyWindow (main); FakeKeys::front = nullptr; }

    static LPARAM flags (UINT vk, bool up, bool repeat = false) { return (LPARAM) (1u | (MapVirtualKeyW (vk, MAPVK_VK_TO_VSC) << 16) | (up ? 0xC0000000u : repeat ? 0x40000000u : 0u)); }
    // Like a real keyboard: a key goes to the window that holds the focus
    static void down (UINT vk, bool repeat = false) { if (const HWND f = GetFocus()) PostMessageW (f, WM_KEYDOWN, vk, flags (vk, false, repeat)); pump (25); }
    static void up (UINT vk) { if (const HWND f = GetFocus()) PostMessageW (f, WM_KEYUP, vk, flags (vk, true)); pump (15); }
    static void press (UINT vk) { down (vk); up (vk); }
    static void with (UINT vk, bool ctrl, bool shift = false) { BYTE on[256] {}, off[256] {}; if (ctrl) { on[VK_CONTROL] = on[VK_LCONTROL] = 0x80; FakeKeys::down.insert (VK_CONTROL); } if (shift) { on[VK_SHIFT] = on[VK_LSHIFT] = 0x80; FakeKeys::down.insert (VK_SHIFT); } SetKeyboardState (on); press (vk); SetKeyboardState (off); FakeKeys::down.clear(); }

    int keys() const { int n = 0; for (auto& s : seen) n += s.second.keys; return n; }
    int presses() const { int n = 0; for (auto& s : seen) n += s.second.presses; return n; }      // only the release of a used key may reach the host (JUCE's behaviour)
    // A single Space: the main form sees exactly one press and one release, no other window sees anything
    bool plays() { seen.clear(); press (VK_SPACE); const auto s = seen[main]; return s.downs == 1 && s.ups == 1 && keys() - s.keys == 0; }
};