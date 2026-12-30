#pragma once
// Shared helpers of all test files
#include "PluginEditor.h"
#include "Granulator.h"
#include <iostream>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <new>

// Counts allocations on the audio thread
inline thread_local bool countAllocs = false; inline thread_local int allocs = 0;

using namespace juce;
inline int fails = 0, checks = 0;
inline void check (bool ok, const String& what) { ++checks; if (! ok) { ++fails; std::cout << "  FAIL: " << what << std::endl; } }
// A limit on CPU load. With RAF_NO_TIMING set (shared build machines) it is reported but does not count
inline void timing (bool ok, const String& what) { if (ok || SystemStats::getEnvironmentVariable ("RAF_NO_TIMING", {}).isEmpty()) check (ok, what); else std::cout << "note: over the CPU limit on this computer: " << what << std::endl; }
// A light theme that comes with FL Studio; does not exist without FL
inline File flThemes() { const auto keep = ThemeManager::flOverride; ThemeManager::flOverride = File::getSpecialLocation (File::tempDirectory).getChildFile ("raf-no-fl/x"); const auto f = ThemeManager::flThemeFolder(); ThemeManager::flOverride = keep; return f; }
inline File flLightTheme() { return flThemes().getChildFile ("Light tangerine.flstheme"); }

inline double hostBpm = 140;
struct Host : AudioPlayHead
{
    PositionInfo info; double ppq = 0; int64 samples = 0; bool playing = true;
    Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (hostBpm); p.setPpqPosition (ppq); p.setIsPlaying (playing); p.setTimeInSamples (samples); p.setTimeInSeconds ((double) samples / 48000.0); return p; }
    void advance (int n) { samples += n; if (playing) ppq += n / 48000.0 * hostBpm / 60.0; }
};

struct Sig { std::vector<float> l, r; explicit Sig (int n = 0) : l ((size_t) n), r ((size_t) n) {} int size() const { return (int) l.size(); } };

// Drum-like bursts + saw + noise
inline Sig testSignal (int n)
{
    Sig s (n); Random rnd (7); double ph = 0;
    for (int i = 0; i < n; ++i) { ph += 110.0 / 48000; ph -= std::floor (ph); const float env = std::exp (-(float) (i % 12000) / 3000.0f), x = 0.35f * (float) (2 * ph - 1) + 0.4f * env * (rnd.nextFloat() * 2 - 1); s.l[(size_t) i] = x; s.r[(size_t) i] = 0.8f * x + 0.05f * (rnd.nextFloat() - 0.5f); }
    return s;
}

inline Sig run (RafProcessor& p, const Sig& in, const std::vector<int>& blocks, bool side = false, double* seconds = nullptr, MidiBuffer* firstMidi = nullptr)
{
    Host h; p.setPlayHead (&h); Sig out (in.size()); int o = 0; size_t b = 0; double t = 0;
    while (o < in.size())
    {
        const int n = jmin (blocks[b++ % blocks.size()], in.size() - o); AudioBuffer<float> buf (p.getTotalNumInputChannels(), n); buf.clear(); for (int i = 0; i < n; ++i) { buf.setSample (0, i, in.l[(size_t) (o + i)]); buf.setSample (1, i, in.r[(size_t) (o + i)]); if (side && buf.getNumChannels() > 3) { buf.setSample (2, i, in.l[(size_t) (o + i)]); buf.setSample (3, i, in.l[(size_t) (o + i)]); } }
        MidiBuffer m; if (o == 0 && firstMidi) m = *firstMidi; const auto t0 = Time::getHighResolutionTicks(); countAllocs = true; p.processBlock (buf, m); countAllocs = false; t += Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        for (int i = 0; i < n; ++i) { out.l[(size_t) (o + i)] = buf.getSample (0, i); out.r[(size_t) (o + i)] = buf.getSample (1, i); } o += n; h.advance (n);
    }
    p.setPlayHead (nullptr); if (seconds) *seconds = t; return out;
}
inline float peak (const Sig& s, int from = 0) { float p = 0; for (int i = from; i < s.size(); ++i) p = jmax (p, std::abs (s.l[(size_t) i]), std::abs (s.r[(size_t) i])); return p; }
inline bool finite (const Sig& s) { for (int i = 0; i < s.size(); ++i) if (! finiteBits ((float) s.l[(size_t) i]) || ! finiteBits ((float) s.r[(size_t) i])) return false; return true; }
inline float diff (const Sig& a, const Sig& b, int from = 0, int shift = 0) { float d = 0; for (int i = from; i + shift < jmin (a.size(), b.size()); ++i) d = jmax (d, std::abs (a.l[(size_t) i] - b.l[(size_t) (i + shift)]), std::abs (a.r[(size_t) i] - b.r[(size_t) (i + shift)])); return d; }
inline float rms (const Sig& s, int from, int to) { double e = 0; for (int i = from; i < to; ++i) e += s.l[(size_t) i] * s.l[(size_t) i]; return (float) std::sqrt (e / (to - from)); }
// Goertzel: magnitude of a single frequency
inline float mag (const Sig& s, double hz, int from) { double re = 0, im = 0; const int n = s.size() - from; for (int i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * i / n), a = MathConstants<double>::twoPi * hz * i / 48000; re += w * s.l[(size_t) (from + i)] * std::cos (a); im += w * s.l[(size_t) (from + i)] * std::sin (a); } return (float) (std::sqrt (re * re + im * im) * 4 / n); }
inline Sig sine (double hz, int n, float a = 0.5f) { Sig s (n); for (int i = 0; i < n; ++i) s.l[(size_t) i] = s.r[(size_t) i] = a * (float) std::sin (MathConstants<double>::twoPi * hz * i / 48000); return s; }
inline std::unique_ptr<RafProcessor> make() { auto p = std::make_unique<RafProcessor>(); p->prepareToPlay (48000, 512); return p; }
inline void pump (int ms) { const auto end = Time::getMillisecondCounter() + (uint32) ms; while (Time::getMillisecondCounter() < end) { MSG msg; while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&msg); DispatchMessageW (&msg); } Thread::sleep (2); } }
inline int nativeSpaces = 0;
inline LRESULT CALLBACK hostProc (HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_KEYDOWN && w == VK_SPACE) ++nativeSpaces; return DefWindowProcW (h, m, w, l); }
inline HWND makeHostWindow() { WNDCLASSW c {}; c.lpfnWndProc = hostProc; c.hInstance = GetModuleHandleW (nullptr); c.lpszClassName = L"RafTestHost"; RegisterClassW (&c); return CreateWindowExW (0, L"RafTestHost", L"Raf test", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN, GetSystemMetrics (SM_XVIRTUALSCREEN) + GetSystemMetrics (SM_CXVIRTUALSCREEN) + 100, 80, 400, 200, nullptr, nullptr, c.hInstance, nullptr); }
inline HWND deepest (HWND h) { while (HWND c = GetWindow (h, GW_CHILD)) h = c; return h; }
template <typename T> inline void collect (Component& c, std::vector<T*>& out) { for (auto* k : c.getChildren()) { if (auto* x = dynamic_cast<T*> (k)) out.push_back (x); collect<T> (*k, out); } }
struct GestureLog : AudioProcessorParameter::Listener { int begins = 0, ends = 0, values = 0; void parameterValueChanged (int, float) override { ++values; } void parameterGestureChanged (int, bool b) override { b ? ++begins : ++ends; } };
inline AudioProcessorParameter* hp (RafProcessor& p, const char* id) { return p.apvts.getParameter (id); }
inline Image grabWindow (HWND w) { RECT r; GetClientRect (w, &r); const int W = r.right, H = r.bottom; HDC s = GetDC (nullptr), md = CreateCompatibleDC (s); HBITMAP bm = CreateCompatibleBitmap (s, W, H); SelectObject (md, bm); PrintWindow (w, md, PW_CLIENTONLY | 2); BITMAPINFO bi {}; bi.bmiHeader = { sizeof (BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }; std::vector<uint32> px ((size_t) (W * H)); GetDIBits (md, bm, 0, (UINT) H, px.data(), &bi, DIB_RGB_COLORS); Image im (Image::RGB, W, H, false); for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) im.setPixelAt (x, y, Colour (0xff000000u | px[(size_t) (y * W + x)])); DeleteObject (bm); DeleteDC (md); ReleaseDC (nullptr, s); return im; }
