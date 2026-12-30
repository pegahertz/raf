#pragma once
// Audio source, image and measuring tools of the UI tests
#include "UiBench.h"
#include <intrin.h>
#include <set>

inline void say (const String& s) { std::cout << "param " << s << std::endl; }

struct PadLog : AudioProcessorListener
{
    int begins = 0, ends = 0, moves = 0; std::set<int> which; AudioProcessor& p; explicit PadLog (AudioProcessor& q) : p (q) { p.addListener (this); } ~PadLog() override { p.removeListener (this); }
    void audioProcessorParameterChanged (AudioProcessor*, int i, float) override { ++moves; which.insert (i); }
    void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (AudioProcessor*, int) override { ++begins; }
    void audioProcessorParameterChangeGestureEnd (AudioProcessor*, int) override { ++ends; }
    void clear() { begins = ends = moves = 0; which.clear(); }
};

// Audio runs without a gap; the UI timer runs after each block as well
struct Tape
{
    RafProcessor& p; Host h; int64 pos = 0; explicit Tape (RafProcessor& q) : p (q) { p.setPlayHead (&h); allocs = 0; } ~Tape() { p.setPlayHead (nullptr); }
    template <typename F> void go (int blocks, F&& f, int wait = 9)
    {
        for (int k = 0; k < blocks; ++k)
        {
            AudioBuffer<float> b (4, 512); b.clear(); for (int i = 0; i < 512; ++i) { float l = 0, r = 0; f (pos + i, h.ppq + i / 48000.0 * hostBpm / 60, l, r); b.setSample (0, i, l); b.setSample (1, i, r); }
            MidiBuffer m; countAllocs = true; p.processBlock (b, m); countAllocs = false; h.advance (512); pos += 512; if (wait > 0) pump (wait);
        }
    }
};
inline float saw (int64 i, double hz) { const double x = (double) i * hz / 48000; return (float) (2 * (x - std::floor (x)) - 1); }
inline float tone (int64 i, double hz) { return (float) std::sin (MathConstants<double>::twoPi * hz * (double) i / 48000); }
// An 808 per beat + a short snare in between: for screenshots and graph tests
inline void beat (int64 i, double ppq, float& l, float& r)
{
    const double t = (ppq - std::floor (ppq)) * 60 / hostBpm, u = (ppq - 0.5 - std::floor (ppq - 0.5)) * 60 / hostBpm; static Random rnd (5); const double ph = MathConstants<double>::twoPi * (46.25 * t + 6.0 * (1 - std::exp (-t * 28)));
    const float k = (float) (std::sin (ph) * std::exp (-t * 6)) * 0.85f, n = (rnd.nextFloat() * 2 - 1) * (float) std::exp (-u * 26) * 0.45f, s = 0.10f * saw (i, 185); l = k + n + s; r = k + 0.7f * n - 0.4f * s;
}

inline Image pictureOf (Component& c, float zoom = 1) { return c.createComponentSnapshot (c.getLocalBounds(), true, zoom); }
inline int inked (const Image& im, int x, int top, int bottom, Colour c) { int n = 0; for (int y = top; y < bottom; ++y) { const auto q = im.getPixelAt (x, y); if (std::abs (q.getRed() - c.getRed()) + std::abs (q.getGreen() - c.getGreen()) + std::abs (q.getBlue() - c.getBlue()) < 90) ++n; } return n; }
inline ModuleCard* cardOf (Desk& d, Module* m) { for (auto* c : d.all<ModuleCard>()) if (c->module.get() == m) return c; return nullptr; }
inline IconButton* iconIn (Component& root, IconButton::Kind k) { std::vector<IconButton*> v; collect<IconButton> (root, v); for (auto* b : v) if (b->kind == k && b->isShowing()) return b; return nullptr; }
template <typename T> inline T* only (Component& root) { std::vector<T*> v; collect<T> (root, v); for (auto* x : v) if (x->isShowing()) return x; return nullptr; }
inline double cpuSeconds() { static const double hz = [] { const double t0 = Time::getMillisecondCounterHiRes(); const auto a = __rdtsc(); while (Time::getMillisecondCounterHiRes() - t0 < 100) {} return (double) (__rdtsc() - a) / ((Time::getMillisecondCounterHiRes() - t0) * 0.001); }(); ULONG64 c = 0; QueryProcessCycleTime (GetCurrentProcess(), &c); return (double) c / hz; }      // CPU time used by this program
