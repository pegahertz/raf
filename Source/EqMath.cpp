#include "EqMath.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace eq
{
static constexpr double pi = 3.14159265358979323846;
static double sq (double x) { return x * x; }

// Butterworth stages; Q applies only to the steepest one. Q = 1 -> exact Butterworth
static double cutQ (const Spec& s, int i)
{
    static const double b1[] { 0.70710678 }, b2[] { 0.54119610, 1.30656296 }, b4[] { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
    const double* t[] { b1, b2, b4 }; const int n = sections (s); return t[s.slope][i] * (i == n - 1 ? s.q : 1.0);
}
static double shelfQ (const Spec& s) { return std::min (s.q, 3.0) * 0.70710678; }      // above 3 it stops being a shelf and becomes a double resonance

int sections (const Spec& s) { return isCut (s.type) ? 1 << std::clamp (s.slope, 0, 2) : 1; }

//============================================================================== analogue prototype
// |H|^2 = (n0 + n1 x + n2 x^2) / (d0 + d1 x + d2 x^2),  x = (f / f0)^2
struct Ratio { double n0, n1, n2, d0, d1, d2; };
static int ratios (const Spec& s, Ratio* out)
{
    const double A = std::pow (10.0, s.gain / 40.0), A2 = A * A, m = A / sq (shelfQ (s)) - 2 * A;
    switch (s.type)
    {
        case bell:      out[0] = { 1, A2 / sq (s.q) - 2, 1, 1, 1 / (A2 * sq (s.q)) - 2, 1 }; return 1;
        case lowShelf:  out[0] = { A2 * A2, A2 * m, A2, 1, m, A2 }; return 1;
        case highShelf: out[0] = { A2, A2 * m, A2 * A2, A2, m, 1 }; return 1;
        case tilt:      out[0] = { 1, m, A2, A2, m, 1 }; return 1;
        case notch:     out[0] = { 1, -2, 1, 1, 1 / sq (s.q) - 2, 1 }; return 1;
        default: break;
    }
    const int n = sections (s); for (int i = 0; i < n; ++i) { const double d = 1 / sq (cutQ (s, i)) - 2; if (s.type == lowCut) out[i] = { 0, 0, 1, 1, d, 1 }; else out[i] = { 1, 0, 0, 1, d, 1 }; } return n;
}
double analog (const Spec& s, double hz)
{
    Ratio r[maxSections]; const int n = ratios (s, r); const double x = sq (hz / s.hz); double m = 1; for (int i = 0; i < n; ++i) m *= (r[i].n0 + x * (r[i].n1 + x * r[i].n2)) / (r[i].d0 + x * (r[i].d1 + x * r[i].d2)); return std::sqrt (std::max (0.0, m));
}
void analog (const Spec& s, const float* hz, float* out, int n)
{
    Ratio r[maxSections]; const int k = ratios (s, r); const float inv = (float) (1.0 / sq (s.hz)); std::fill (out, out + n, 1.0f);
    for (int j = 0; j < k; ++j)
    {
        const float a = (float) r[j].n0, b = (float) r[j].n1, c = (float) r[j].n2, d = (float) r[j].d0, e = (float) r[j].d1, f = (float) r[j].d2;
        for (int i = 0; i < n; ++i) { const float x = hz[i] * hz[i] * inv; out[i] *= (a + x * (b + x * c)) / (d + x * (e + x * f)); }
    }
    for (int i = 0; i < n; ++i) out[i] = std::sqrt (std::max (0.0f, out[i]));
}

//============================================================================== matched design
struct Poly { double c0, c1, c2; };      // c0 + c1 z^-1 + c2 z^-2

static Poly poles (double w0, double Q)
{
    const double q = 0.5 / Q, r = std::exp (-q * w0), root = std::sqrt (std::abs (1 - q * q)) * w0;
    return { 1, -2 * r * (q <= 1 ? std::cos (root) : std::cosh (root)), r * r };
}
// |P|^2 = P0 phi0 + P1 phi1 + P2 phi2
struct Power { double p0, p1, p2; double at (double w) const { const double f1 = sq (std::sin (w * 0.5)), f0 = 1 - f1; return p0 * f0 + p1 * f1 + p2 * 4 * f0 * f1; } };
static Power power (const Poly& p) { return { sq (p.c0 + p.c1 + p.c2), sq (p.c0 - p.c1 + p.c2), -4 * p.c0 * p.c2 }; }
// Minimum-phase polynomial from a squared magnitude
static Poly root (Power b)
{
    b.p0 = std::max (0.0, b.p0); b.p1 = std::max (0.0, b.p1); const double s0 = std::sqrt (b.p0), s1 = std::sqrt (b.p1), W = 0.5 * (s0 + s1);
    const double b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + b.p2))); return { b0, 0.5 * (s0 - s1), b0 > 1.0e-30 ? -b.p2 / (4 * b0) : 0 };
}
// Numerator that hits the given magnitudes at DC, at Nyquist and at 'w'
static Poly match (const Poly& a, double w, double dc2, double ny2, double at2)
{
    const auto A = power (a); const double f1 = sq (std::sin (w * 0.5)), f0 = 1 - f1; Power B { A.p0 * dc2, A.p1 * ny2, 0 };
    B.p2 = (A.at (w) * at2 - B.p0 * f0 - B.p1 * f1) / (4 * f0 * f1); return root (B);
}

static Section toSvf (const Poly& b, const Poly& a)
{
    const double lo = (a.c0 + a.c1 + a.c2) / a.c0, hi = (a.c0 - a.c1 + a.c2) / a.c0, g = std::sqrt (lo / hi), k = 2 * (1 - a.c2 / a.c0) / (g * hi);
    const double h = (b.c0 - b.c1 + b.c2) / a.c0 / hi, l = (b.c0 + b.c1 + b.c2) / a.c0 / lo, m = 2 * (b.c0 - b.c2) / a.c0 / (g * hi); return { g, k, h, m - h * k, l - h };
}

static void matched (const Spec& s, double sr, Section* out)
{
    const double w0 = 2 * pi * s.hz / sr, ny = sr * 0.5; auto pw = [&] (const Spec& x, double hz) { return sq (analog (x, hz)); };
    if (s.type == bell)
    {
        // A cut is the exact inverse of a boost: poles and zeros swap places
        Spec up = s; up.gain = std::abs (s.gain); const double A = std::pow (10.0, up.gain / 40.0); const auto a = poles (w0, A * s.q); const auto P = power (a);
        const double f1 = sq (std::sin (w0 * 0.5)), f0 = 1 - f1, G2 = sq (A * A), R1 = P.at (w0) * G2, R2 = (-P.p0 + P.p1 + 4 * (f0 - f1) * P.p2) * G2; Power B { P.p0, 0, 0 };
        B.p2 = (R1 - R2 * f1 - B.p0) / (4 * f1 * f1); B.p1 = R2 + B.p0 + 4 * (f1 - f0) * B.p2; const auto b = root (B); out[0] = s.gain >= 0 ? toSvf (b, a) : toSvf (a, b); return;
    }
    if (s.type == lowShelf || s.type == highShelf || s.type == tilt)
    {
        // Designs the side whose poles stay below the corner (Low: boost, High: cut); the other one is its inverse, so no pole ever goes past Nyquist
        const bool low = s.type == lowShelf, flip = low ? s.gain < 0 : s.gain > 0; Spec d = s; d.type = low ? lowShelf : highShelf; d.gain = flip ? -s.gain : s.gain;
        const double A = std::pow (10.0, std::abs (s.gain) / 40.0), wp = w0 / std::sqrt (A); const auto a = poles (wp, shelfQ (s)); const double wm = std::min (w0, 0.6 * pi);
        const auto b = match (a, wm, pw (d, 0), pw (d, ny), pw (d, wm * sr / (2 * pi))); out[0] = flip ? toSvf (a, b) : toSvf (b, a);
        if (s.type == tilt) { const double t = std::pow (10.0, -s.gain / 40.0); out[0].m0 *= t; out[0].m1 *= t; out[0].m2 *= t; } return;
    }
    if (s.type == notch)
    {
        const auto a = poles (w0, s.q); const double c = (1 + a.c1 + a.c2) / (2 - 2 * std::cos (w0)); out[0] = toSvf ({ c, -2 * c * std::cos (w0), c }, a); return;
    }
    for (int i = 0; i < sections (s); ++i)
    {
        const double Q = cutQ (s, i); const auto a = poles (w0, Q); const auto P = power (a); const double f1 = sq (std::sin (w0 * 0.5)), f0 = 1 - f1;
        if (s.type == lowCut) { const double c = Q * std::sqrt (P.at (w0)) / (4 * f1); out[i] = toSvf ({ c, -2 * c, c }, a); }
        else { const double s0 = std::sqrt (P.p0), s1 = std::sqrt (std::max (0.0, (P.at (w0) * Q * Q - P.p0 * f0) / f1)), b0 = 0.5 * (s0 + s1); out[i] = toSvf ({ b0, s0 - b0, 0 }, a); }
    }
}

//============================================================================== classic design
static void bilinear (const Spec& s, double sr, Section* out)
{
    const double t = std::tan (pi * s.hz / sr), A = std::pow (10.0, s.gain / 40.0), rA = std::sqrt (A), ks = 1 / shelfQ (s);
    switch (s.type)
    {
        case bell:      { const double k = 1 / (s.q * A); out[0] = { t, k, 1, k * (A * A - 1), 0 }; break; }
        case lowShelf:  out[0] = { t / rA, ks, 1, ks * (A - 1), A * A - 1 }; break;
        case highShelf: out[0] = { t * rA, ks, A * A, ks * (1 - A) * A, 1 - A * A }; break;
        case tilt:      out[0] = { t * rA, ks, A, ks * (1 - A), (1 - A * A) / A }; break;
        case notch:     { const double k = 1 / s.q; out[0] = { t, k, 1, -k, 0 }; break; }
        default:        for (int i = 0; i < sections (s); ++i) { const double k = 1 / cutQ (s, i); if (s.type == lowCut) out[i] = { t, k, 1, -k, -1 }; else out[i] = { t, k, 0, 0, 1 }; } break;
    }
}

void design (const Spec& in, double sr, bool match, Section* out)
{
    Spec s = in; s.hz = std::clamp (s.hz, 5.0, sr * 0.48); s.q = std::clamp (s.q, 0.02, 100.0); s.slope = std::clamp (s.slope, 0, 2); if (match) matched (s, sr, out); else bilinear (s, sr, out);
}

double magnitude (const Section* c, int n, double hz, double sr)
{
    // Response of the TPT SVF: s -> (1 - z^-1) / (g (1 + z^-1)) = j tan (w / 2) / g
    const double T = std::tan (std::min (pi * hz / sr, pi * 0.49999)); double m = 1;
    for (int i = 0; i < n; ++i) { const std::complex<double> s (0, T / c[i].g), d = s * s + c[i].k * s + 1.0; m *= std::abs (c[i].m0 + (c[i].m1 * s + c[i].m2) / d); } return m;
}
}
