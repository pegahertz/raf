#pragma once
// Shared tools of the measuring tests
#include "TestCommon.h"

inline constexpr double tau = MathConstants<double>::twoPi;
inline float dB (double g) { return (float) (20 * std::log10 (jmax (1.0e-9, g))); }
inline Sig impulse (int n, int at, float l = 0.25f, float r = 0.25f) { Sig s (n); s.l[(size_t) at] = l; s.r[(size_t) at] = r; return s; }
// Magnitude of an impulse response at a single frequency
inline double response (const std::vector<float>& h, double hz, double sr, double unit) { double re = 0, im = 0; for (size_t i = 0; i < h.size(); ++i) { const double a = tau * hz * (double) i / sr; re += h[i] * std::cos (a); im -= h[i] * std::sin (a); } return std::sqrt (re * re + im * im) / unit; }
// The sharpest kink inside a sine: a click stands out alone in the second difference
inline float kink (const Sig& s, int from, int to) { float m = 0; for (int i = jmax (2, from); i < to; ++i) for (auto* v : { &s.l, &s.r }) m = jmax (m, std::abs ((*v)[(size_t) i] - 2 * (*v)[(size_t) i - 1] + (*v)[(size_t) i - 2])); return m; }

struct One
{
    std::unique_ptr<RafProcessor> p; Module::Ptr m; double sr;
    explicit One (const char* type, double rate = 48000) : sr (rate) { p = std::make_unique<RafProcessor>(); p->prepareToPlay (sr, 512); if (type != nullptr) m = p->rack.addInternal (0, -1, type); p->setLatencySamples (p->rack.getLatency()); }
    void set (const char* id, float v) { m->find (id)->setValue (v); } void set (const String& id, float v) { m->find (id)->setValue (v); }
    void sync() { p->rack.changed(); p->setLatencySamples (p->rack.getLatency()); } int lat() const { return p->getLatencySamples(); }
    Sig go (const Sig& in, int block = 480) { return run (*p, in, { block }); }
    void band (int b, int type, float hz, float gain, float q, int slope = 1, int chan = 0) { const String s = "b" + String (b) + "_"; set (s + "type", (float) type); set (s + "freq", hz); set (s + "gain", gain); set (s + "q", q); set (s + "slope", (float) slope); set (s + "chan", (float) chan); set (s + "on", 1); }
};
