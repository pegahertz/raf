#pragma once

// Filter design for Pro EQ. Does not depend on JUCE.
//
// All three responses come from the same analogue prototype:
//   bilinear : classic bilinear transform (Zero Latency). The bell narrows towards Nyquist.
//   matched  : after M. Vicanek, "Matched Second Order Digital Filters" (2016) (Natural Phase). Poles come from the analogue
//              poles through z = exp(sT), numerators from matching squared magnitudes; no narrowing near Nyquist.
//   analog   : the prototype's own magnitude (the Linear Phase FIR is sampled directly from it).
// Coefficients are converted to a state variable (TPT SVF) structure, which stays stable under fast modulation.
namespace eq
{
enum Type { bell, lowShelf, highShelf, lowCut, highCut, notch, tilt, numTypes };
constexpr int maxSections = 4;

struct Spec
{
    int type = bell; double hz = 1000, gain = 0, q = 1; int slope = 1;      // slope: 0 = 12, 1 = 24, 2 = 48 dB/oct (Cut only)
    bool operator== (const Spec& o) const { return type == o.type && hz == o.hz && gain == o.gain && q == o.q && slope == o.slope; }
};

inline bool isCut (int type)   { return type == lowCut || type == highCut; }
inline bool hasGain (int type) { return type == bell || type == lowShelf || type == highShelf || type == tilt; }
inline bool canMove (int type) { return type == bell || type == lowShelf || type == highShelf; }      // types that can be Dynamic

// y = m0 * x + m1 * bp + m2 * lp;  g = tan (w / 2), k = 1 / Q
struct Section { double g = 0, k = 1, m0 = 1, m1 = 0, m2 = 0; };

int    sections (const Spec&);
void   design (const Spec&, double sampleRate, bool matched, Section* out);      // out: sections (spec) entries
double analog (const Spec&, double hz);                                          // magnitude of the prototype (linear)
void   analog (const Spec&, const float* hz, float* out, int n);                 // the same for many points
double magnitude (const Section*, int n, double hz, double sampleRate);          // magnitude of the digital filter (linear)
}
