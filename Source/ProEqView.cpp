#include "ProEqView.h"

using namespace juce;

namespace
{
constexpr float fMin = 20, fMax = 20000, floorDb = -84, topDb = 6;      // vertical range of the spectrum
const char* const typeNames[] { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt" };
const char* const chanNames[] { "Stereo", "Mid", "Side", "Left", "Right" }; const char* const chanShort[] { "", "M", "S", "L", "R" };
const char* const tiltNames[] { "Tilt: flat", "Tilt: 3 dB/oct", "Tilt: 4.5 dB/oct" }; constexpr float tilts[] { 0, 3, 4.5f }, meterFloor = -60;
String hzText (float hz) { return hz >= 1000 ? String (hz / 1000, 2) + " kHz" : String (roundToInt (hz)) + " Hz"; }
String dbText (float db) { return (db > 0.04f ? "+" : "") + String (db, 1) + " dB"; }
}

EqGraph::EqGraph (Ui& u, ProEq& e, bool big) : bar (*this), ui (u), q (e), keep (&e), large (big), fft (12), in (4096), out (4096), window (4096)
{
    for (size_t i = 0; i < window.size(); ++i) window[i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) window.size());
    setTooltip (String (large ? "Drag the curve, or double-click: add a band" : "Double-click: add a band") + " (a shelf below 100 Hz and above 8 kHz).  Drag: frequency and gain (Shift: fine, Alt: listen to the band while holding).  Wheel: Q.  Right-click: type, channel, dynamic, delete"); setWantsKeyboardFocus (false); addChildComponent (bar);
}
// The sidechain is warm orange in every theme, darker on a light one
Colour EqGraph::sideColour() { const Colour x (0xffff8f4a); return col::line.getPerceivedBrightness() > 0.4f ? x.withMultipliedSaturation (1.25f).darker (0.55f) : x; }
Colour EqGraph::colour (int b) { return activeTheme.sources[b % 10]; }
// Channel colours do not depend on the theme: Mid yellow, Side blue, Left green, Right pink. They get darker on a light theme
Colour EqGraph::channelColour (int c)
{
    static const uint32 k[] { 0xffffffff, 0xfff5b83d, 0xff45c4f7, 0xff63d98a, 0xfff2709c }; if (c == ProEq::stereo) return col::text; const Colour x (k[jlimit (0, 4, c)]); return col::line.getPerceivedBrightness() > 0.4f ? x.withMultipliedSaturation (1.3f).darker (1.5f) : x;
}
// A4 = 440 Hz. The nearest note, with its deviation when that exceeds 3 cents
String EqGraph::noteText (float f)
{
    static const char* const names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; const float m = 69 + 12 * std::log2 (jmax (1.0f, f) / 440.0f); const int n = roundToInt (m), c = roundToInt ((m - (float) n) * 100); String s; s << names[(n % 12 + 12) % 12] << (n / 12 - 1); if (std::abs (c) > 3) s << (c > 0 ? " +" : " -") << std::abs (c) << "c"; return s;
}

//============================================================================== axes
Rectangle<float> EqGraph::plot() const { auto r = getLocalBounds().toFloat(); return large ? r.reduced (10, 8).withTrimmedBottom (10).withTrimmedRight (20) : r.reduced (5, 5); }
float EqGraph::xOf (float f) const { const auto p = plot(); return p.getX() + p.getWidth() * std::log (f / fMin) / std::log (fMax / fMin); }
float EqGraph::hzOf (float x) const { const auto p = plot(); return fMin * std::pow (fMax / fMin, jlimit (0.0f, 1.0f, (x - p.getX()) / jmax (1.0f, p.getWidth()))); }
float EqGraph::yOf (float db) const { const auto p = plot(); return p.getCentreY() - db / span * p.getHeight() * 0.5f; }
float EqGraph::dbOf (float y) const { const auto p = plot(); return (p.getCentreY() - y) / jmax (1.0f, p.getHeight() * 0.5f) * span; }
Point<float> EqGraph::node (int b) const { const float g = eq::hasGain ((int) q.base (b, ProEq::type)) ? q.base (b, ProEq::gain) : 0.0f; return { xOf (q.base (b, ProEq::freq)), yOf (jlimit (-span, span, g)) }; }
int EqGraph::hitAt (Point<float> m) const { int best = -1; float d = large ? 13.0f : 9.0f; for (int b = 0; b < ProEq::maxBands; ++b) if (q.bandOn (b)) if (const float x = m.getDistanceFrom (node (b)) - (b == q.selected ? 2.0f : 0.0f); x < d) { d = x; best = b; } return best; }

void EqGraph::resized()
{
    const int n = jmax (2, (int) plot().getWidth() + 1); hz.resize ((size_t) n); for (int i = 0; i < n; ++i) hz[(size_t) i] = fMin * std::pow (fMax / fMin, (float) i / (float) (n - 1)); mode = -1; for (auto& l : level) l.assign ((size_t) jlimit (32, 280, n / 4), 0.0f); quiet = true;
}

//============================================================================== calculation
void EqGraph::response (const eq::Spec& s, std::vector<float>& db) const
{
    const int n = (int) hz.size(); db.resize ((size_t) n); if (mode == ProEq::linear) eq::analog (s, hz.data(), db.data(), n);
    else { eq::Section c[eq::maxSections]; eq::design (s, q.rate(), mode == ProEq::natural, c); const int k = eq::sections (s); for (int i = 0; i < n; ++i) db[(size_t) i] = (float) eq::magnitude (c, k, jmin ((double) hz[(size_t) i], q.rate() * 0.4999), q.rate()); }
    for (auto& x : db) x = Decibels::gainToDecibels (x, -90.0f);
}
// The smallest range that fits: 12, 24 or 30 dB. Does not change while a node is dragged
bool EqGraph::pickRange()
{
    if (held >= 0) return false; float m = 0; for (int b = 0; b < ProEq::maxBands; ++b) if (q.bandOn (b)) { const auto s = q.spec (b, false); m = jmax (m, std::abs ((float) s.gain), q.dynamic (b) ? std::abs ((float) s.gain + q.base (b, ProEq::range)) : 0.0f); }
    const float w = m > 24 ? 30.0f : m > 12 ? 24.0f : 12.0f; if (exactlyEqual (w, span)) return false; span = w; return true;
}

void EqGraph::refresh()
{
    if ((getPeer() != nullptr && ! isShowing()) || hz.empty() || (! large && ui.expanded >= 0)) return; if (wheelIdle > 0 && --wheelIdle == 0) ui.rack.commit();
    Key key; const int m = q.heardMode(); const bool all = m != mode; mode = m; bool changed = pickRange() || all; key << m << span << hover << held << heldRange << (rangeHot ? 1 : 0) << q.selected << q.solo.load();
    for (int b = 0; b < ProEq::maxBands; ++b)
    {
        auto& c = bands[b]; const bool on = q.bandOn (b); if (on != c.on) { c.on = on; changed = true; } if (const bool off = q.bypassed (b); off != c.off) { c.off = off; changed = true; } key << (on ? c.off ? 2 : 1 : 0); if (! on) continue; const bool dyn = q.dynamic (b); const int ch = (int) q.live (b, ProEq::chan); auto s = q.spec (b, true); auto f = s; f.gain = jlimit (-30.0, 30.0, f.gain + q.base (b, ProEq::range)); if (dyn && ! q.bypass) s.gain = jlimit (-30.0, 30.0, s.gain + std::round (q.dynUi[b].load() * 20) / 20.0);
        if (all || ! (s == c.spec) || c.db.size() != hz.size()) { c.spec = s; response (s, c.db); changed = true; } if (dyn && (all || ! c.dyn || ! (f == c.far) || c.limit.size() != hz.size())) { c.far = f; response (f, c.limit); changed = true; } if (dyn != c.dyn || ch != c.chan) { c.dyn = dyn; c.chan = ch; changed = true; }
        if (dyn) { const auto z = q.spec (b, true); if (all || ! (z == c.still) || c.rest.size() != hz.size()) { c.still = z; response (z, c.rest); changed = true; } }
        const auto p = node (b); key << p.x << p.y << (float) s.gain << (float) s.hz << (float) s.q << s.type << s.slope;
    }
    if (changed)
    {
        // If a band belongs to a channel, two sums are drawn: Mid / Side or Left / Right
        split = sides = false; for (auto& c : bands) if (c.on && ! c.off && c.chan != ProEq::stereo) { split = true; sides |= c.chan == ProEq::left || c.chan == ProEq::right; }
        for (int k = 0; k < (split ? 2 : 1); ++k) { sum[k].assign (hz.size(), 0.0f); for (auto& c : bands) if (c.on && ! c.off && (c.chan == ProEq::stereo || (k == 0 ? c.chan == ProEq::mid || c.chan == ProEq::left : c.chan == ProEq::side || c.chan == ProEq::right))) for (size_t i = 0; i < hz.size(); ++i) sum[k][i] += c.db[i]; }
    }
    placeBar(); if (ghost && ! underMouse()) unhaunt(); if (ghostMoved) { ghostMoved = false; repaint(); }
    // Threshold meter: only its own strip is refreshed
    { const int b = meterBand(); const float d = b < 0 ? -100.0f : std::round (jlimit (meterFloor - 1, 6.0f, q.bypass ? -100.0f : q.levelUi[b].load()) * 2) * 0.5f, t = b < 0 ? 1.0f : q.live (b, ProEq::thr); if (b != shownMeter || ! exactlyEqual (d, meterDb) || ! exactlyEqual (t, meterThr)) { shownMeter = b; meterDb = d; meterThr = t; if (large) repaint (thresholdBar().expanded (6, 17).withTrimmedRight (-34).toNearestInt()); } }
    const bool spec = analyse(); if (key.h != shown || changed) { shown = key.h; ++rev; moving = 4; repaint(); } else if (moving > 0 && --moving == 0) repaint(); else if (spec) { const auto p = plot(); const float h = jmax (specTop, loudest()); specTop = loudest(); repaint (p.withTop (p.getBottom() - h * p.getHeight() - 3).expanded (1).getSmallestIntegerContainer()); }      // the empty area above the spectrum is not refreshed
}
float EqGraph::loudest() const { float m = 0; for (auto& l : level) for (float x : l) m = jmax (m, x); return m; }

// Input and output in a single complex FFT: the real part is the input, the imaginary part the output
bool EqGraph::analyse()
{
    if (frozen) return false; const int w = q.bypass ? 0 : q.analyzer.load(); const bool side = ! q.bypass && (q.showSide || (w > 0 && q.listensToSide())), any = w > 0 || side; if (w != analyzer || side != sideOn) { analyzer = w; sideOn = side; quiet = false; } if (any) q.feed.store ((int) (q.rate() * 0.2)); const auto head = q.tapHead.load (std::memory_order_acquire); const bool fresh = any && head != seen; seen = head; if (! fresh && quiet) return false;
    constexpr int N = 4096; const int M = (int) level[0].size(); bool loud = false, sideLoud = false;
    // The sidechain has a transform of its own, and only while it is drawn
    if (fresh && side) { sideIn.resize ((size_t) N); sideOut.resize ((size_t) N); for (int i = 0; i < N; ++i) { const float x = q.tapSide[(size_t) ((head - (uint32) N + (uint32) i) & (ProEq::tapSize - 1))].load (std::memory_order_relaxed); sideLoud = sideLoud || std::abs (x) > 1.0e-5f; sideIn[(size_t) i] = { x * window[(size_t) i], 0 }; } if (sideLoud) fft.perform (sideIn.data(), sideOut.data(), false); }
    if (fresh && w > 0) { for (int i = 0; i < N; ++i) { const auto k = (size_t) ((head - (uint32) N + (uint32) i) & (ProEq::tapSize - 1)); const float x = q.tapPre[k].load (std::memory_order_relaxed), y = q.tapPost[k].load (std::memory_order_relaxed); loud = loud || std::abs (x) + std::abs (y) > 1.0e-5f; in[(size_t) i] = { x * window[(size_t) i], y * window[(size_t) i] }; } }
    if (loud) fft.perform (in.data(), out.data(), false); else if (quiet && ! sideLoud) return false;
    auto power = [&] (int k, int c) { const auto& o = c == 2 ? sideOut : out; const auto a = o[(size_t) k], b = std::conj (o[(size_t) ((N - k) & (N - 1))]); return std::norm (c == 1 ? a - b : a + b); }; const float bin = (float) q.rate() / N, incline = tilts[jlimit (0, 2, q.tilt.load())], ratio = std::pow (fMax / fMin, 0.5f / (float) (M - 1)); float moved = 0, top = 0;
    for (int i = 0; i < M; ++i)
    {
        const float f = fMin * std::pow (fMax / fMin, (float) i / (float) (M - 1)), a = f / ratio / bin, b = jmin (f * ratio / bin, N * 0.5f - 1), slope = incline * std::log2 (f / 1000);
        for (int c = 0; c < 3; ++c)
        {
            float t = 0; if (c == 2 ? sideLoud : loud && (c == 1 ? w != 3 : w >= 2))
            {
                float p = 0; if (b - a < 1) { const float x = jmin (f / bin, N * 0.5f - 2); const int k = (int) x; const float u = x - (float) k, p0 = std::log (power (k, c) + 1.0e-20f), p1 = std::log (power (k + 1, c) + 1.0e-20f); p = std::exp (p0 + (p1 - p0) * u); } else for (int k = (int) std::ceil (a); k <= (int) b; ++k) p = jmax (p, power (k, c));
                t = jlimit (0.0f, 1.0f, (10 * std::log10 (p * (4.0f / ((float) N * N)) + 1.0e-20f) + slope - floorDb) / (topDb - floorDb));
            }
            float& l = level[c][(size_t) i]; const float n = t > l ? l + (t - l) * 0.65f : jmax (t, l - 0.022f); moved += std::abs (n - l); l = n; top = jmax (top, n);
        }
    }
    ++specRev; quiet = ! loud && ! sideLoud && top <= 0; return moved > 0.0006f * (float) M;
}
float EqGraph::curveDb (float x) const { return sum[0].empty() ? 0.0f : sum[0][(size_t) jlimit (0, (int) sum[0].size() - 1, roundToInt ((x - plot().getX()) / plot().getWidth() * (float) (sum[0].size() - 1)))]; }
float EqGraph::specLevel (float x, bool post) const { const auto& l = level[post ? 1 : 0]; return l[(size_t) jlimit (0, (int) l.size() - 1, roundToInt ((x - plot().getX()) / plot().getWidth() * (float) (l.size() - 1)))]; }

float EqGraph::sideLevel (float x) const { const auto& l = level[2]; return l[(size_t) jlimit (0, (int) l.size() - 1, roundToInt ((x - plot().getX()) / plot().getWidth() * (float) (l.size() - 1)))]; }

//============================================================================== drawing
// Drops points that lie straight along the curve (deviation of at most tol pixels): the picture stays the same with a tenth of the segments
template <typename Y> static Path slim (int n, float x0, float dx, float tol, Y&& y)
{
    Path l; if (n <= 0) return l; float ax = x0, ay = y (0), px = ax, py = ay, lo = -1.0e9f, hi = 1.0e9f; l.preallocateSpace (jmin (3 * n, 600) + 12); l.startNewSubPath (ax, ay);
    for (int i = 1; i < n; ++i)
    {
        const float x = x0 + (float) i * dx, v = y (i); if (const float s = (v - ay) / (x - ax); s < lo || s > hi) { l.lineTo (px, py); ax = px; ay = py; lo = -1.0e9f; hi = 1.0e9f; }
        const float d = 1.0f / (x - ax); lo = jmax (lo, (v - tol - ay) * d); hi = jmin (hi, (v + tol - ay) * d); px = x; py = v;
    }
    l.lineTo (px, py); return l;
}
void EqGraph::still (Graphics& g) const
{
    const auto r = getLocalBounds().toFloat(), p = plot(); g.setColour (col::line); g.fillRoundedRectangle (r, 4); g.setFont (monoFont (large ? 9.0f : 8.0f));
    for (int d = 1; d <= 4; ++d) for (int k = 1; k < 10; ++k) { const float f = (float) k * std::pow (10.0f, (float) d); if (f <= fMin || f >= fMax) continue; const bool main = k == 1; if (! large && ! main && k != 2 && k != 5) continue; g.setColour (col::text.withAlpha (main ? 0.12f : 0.045f)); g.fillRect (xOf (f) - 0.5f, p.getY(), 1.0f, p.getHeight()); }
    const float step = span <= 12 ? (large ? 3.0f : 6.0f) : span <= 24 ? (large ? 6.0f : 12.0f) : 10.0f; for (float d = -span; d <= span + 0.1f; d += step) { const bool zero = std::abs (d) < 0.1f; g.setColour (col::text.withAlpha (zero ? 0.26f : 0.055f)); g.fillRect (p.getX(), yOf (d) - 0.5f, p.getWidth(), 1.0f); if (large && std::abs (d) < span - 0.1f) { g.setColour (col::dim); g.drawText ((d > 0 ? "+" : "") + String (roundToInt (d)), Rectangle<float> (p.getRight() + 2, yOf (d) - 5, 24, 10), Justification::centredRight, false); } }
    if (large) { g.setColour (col::dim); for (float f : { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f }) { const float x = jlimit (r.getX() + 16, p.getRight() - 8, xOf (f)); g.drawText (f >= 1000 ? String ((int) f / 1000) + "k" : String ((int) f), Rectangle<float> (x - 15, p.getBottom() + 3, 30, 11), Justification::centred, false); } }
}
// The spectrum changes every frame. A path would be cut into triangles by the CPU each time; instead the area and the edge line are written straight to pixels.
// The curve is a cubic B-spline through the points; coverage is computed per pixel, so the edge is smooth
void EqGraph::spectrum (Graphics& g)
{
    if (quiet || (analyzer == 0 && ! sideOn)) return; const auto p = plot(); const float s = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); const int W = (int) std::ceil (p.getWidth() * s), H = (int) std::ceil (p.getHeight() * s), M = (int) level[0].size(); if (W < 4 || H < 4) return;
    if (! pic.isValid() || pic.getWidth() != W || pic.getHeight() != H) { pic = Image (Image::ARGB, W, H, true); picRev = -1; }
    if (picRev != specRev)
    {
        picRev = specRev; const bool both = analyzer == 2; float top = (float) H; auto tops = [&] (const std::vector<float>& l, std::vector<float>& t)
        {
            t.resize ((size_t) W); for (int x = 0; x < W; ++x)
            {
                const float at = (float) x * (float) (M - 1) / (float) (W - 1); const int i = jmin ((int) at, M - 2); const float u = at - (float) i, v = 1 - u; auto y = [&] (int k) { return l[(size_t) jlimit (0, M - 1, k)]; };
                t[(size_t) x] = (float) H * (1 - (v * v * v * y (i - 1) + (3 * u * u * u - 6 * u * u + 4) * y (i) + (3 * v * v * v - 6 * v * v + 4) * y (i + 1) + u * u * u * y (i + 2)) / 6); top = jmin (top, t[(size_t) x]);
            }
        };
        if (analyzer == 0) edge.assign ((size_t) W, (float) H + 9); else tops (level[analyzer == 3 ? 0 : 1], edge); if (sideOn) { tops (level[2], edge3); half3.resize ((size_t) W); for (int x = 0; x < W; ++x) { const float d = 0.5f * (edge3[(size_t) jmin (W - 1, x + 1)] - edge3[(size_t) jmax (0, x - 1)]); half3[(size_t) x] = 0.5f + jmin (3.0f, 0.62f * std::sqrt (1 + d * d)) * s; } } if (both) tops (level[0], back2); else back2.assign ((size_t) W, (float) H + 2); half.resize ((size_t) W); for (int x = 0; x < W; ++x) { const float d = 0.5f * (edge[(size_t) jmin (W - 1, x + 1)] - edge[(size_t) jmax (0, x - 1)]); half[(size_t) x] = 0.5f + jmin (3.0f, 0.5f * std::sqrt (1 + d * d)) * s; }
        const auto c = col::category ("Filter"), t = col::text; const float cr = c.getFloatRed() * 255 /* premultiplied ARGB */, cg = c.getFloatGreen() * 255, cb = c.getFloatBlue() * 255, tr = t.getFloatRed() * 255, tg = t.getFloatGreen() * 255, tb = t.getFloatBlue() * 255; Image::BitmapData bits (pic, Image::BitmapData::writeOnly); const int from = jlimit (0, H, (int) (top - 4 * s)); const float *e = edge.data(), *q = back2.data(), *h = half.data();
        auto shade = [&] (float in, float line, float pre) { const float a = 0.20f * in + 0.55f * line * (1 - 0.20f * in), b = 0.10f * pre * (1 - a); return ((int) ((a + b) * 255 + 0.5f) << 24) | ((int) (cr * a + tr * b + 0.5f) << 16) | ((int) (cg * a + tg * b + 0.5f) << 8) | (int) (cb * a + tb * b + 0.5f); };
        // First the flat fill (one of four colours, SIMD), then the exact calculation for the edge pixels of each column only
        const int k11 = shade (1, 0, 1), k10 = shade (1, 0, 0), k01 = shade (0, 0, 1); fullA.resize ((size_t) W); fullB.resize ((size_t) W); for (int x = 0; x < W; ++x) { fullA[(size_t) x] = (int) std::ceil (e[x]); fullB[(size_t) x] = (int) std::ceil (q[x]); } const int *A = fullA.data(), *B = fullB.data();
        for (int y = 0; y < from; ++y) std::memset (bits.getLinePointer (y), 0, (size_t) W * 4);
        for (int y = from; y < H; ++y) { auto* d = reinterpret_cast<int*> (bits.getLinePointer (y)); for (int x = 0; x < W; ++x) { const int a = -(int) (y >= A[x]), b = -(int) (y >= B[x]); d[x] = (a & b & k11) | (a & ~b & k10) | (~a & b & k01); } }
        for (int x = 0; x < W; ++x)
        {
            auto exact = [&] (int y) { const float yy = (float) y + 1; reinterpret_cast<int*> (bits.getLinePointer (y))[x] = shade (jlimit (0.0f, 1.0f, yy - e[x]), jlimit (0.0f, 1.0f, h[x] - std::abs (yy - 0.5f - e[x])), jlimit (0.0f, 1.0f, yy - q[x])); };
            for (int y = jmax (from, (int) (e[x] - h[x]) - 1), y1 = jmin (H - 1, (int) (e[x] + h[x]) + 1); y <= y1; ++y) exact (y); if (const int y = (int) q[x]; y >= from && y < H) exact (y);
        }
        // The sidechain: a line only, blended over what is there
        if (sideOn) { const auto c3 = sideColour(); const float r3 = c3.getFloatRed() * 255, g3 = c3.getFloatGreen() * 255, b3 = c3.getFloatBlue() * 255; for (int x = 0; x < W; ++x)
        {
            const float e3 = edge3[(size_t) x], w3 = half3[(size_t) x]; if (e3 > (float) H - 0.5f) continue;
            for (int y = jmax (from, (int) (e3 - w3) - 1), y1 = jmin (H - 1, (int) (e3 + w3) + 1); y <= y1; ++y)
            {
                const float a = 0.9f * jlimit (0.0f, 1.0f, w3 - std::abs ((float) y + 0.5f - e3)); if (a <= 0) continue; auto& px = reinterpret_cast<uint32*> (bits.getLinePointer (y))[x]; auto part3 = [&] (int shift, float v) { return (uint32) jlimit (0, 255, (int) (v * a + (float) ((px >> shift) & 255u) * (1 - a) + 0.5f)) << shift; };
                px = part3 (24, 255) | part3 (16, r3) | part3 (8, g3) | part3 (0, b3);
            }
        } }
    }
    g.setOpacity (1.0f); g.drawImageTransformed (pic, AffineTransform::scale (1.0f / s).translated (p.getPosition()));
}
Path EqGraph::trace (const std::vector<float>& db) const { const auto p = plot(); const float mid = p.getCentreY(), k = p.getHeight() * 0.5f / span; return slim ((int) db.size(), p.getX(), p.getWidth() / (float) jmax (1, (int) db.size() - 1), 0.12f, [&] (int i) { return mid - k * jlimit (-2 * span, 2 * span, db[(size_t) i]); }); }
String EqGraph::readout (int b) const
{
    const int t = (int) q.base (b, ProEq::type); const float f = q.base (b, ProEq::freq); String s; s << (b + 1) << "  " << typeNames[t] << "  " << hzText (f) << String (CharPointer_UTF8 (" \xc2\xb7 ")) << noteText (f); if (eq::hasGain (t)) s << "  " << dbText (q.base (b, ProEq::gain)); if (eq::isCut (t)) s << "  " << ProEq::slopeDb ((int) q.base (b, ProEq::slope)) << " dB/oct"; if (t != eq::tilt) s << "  Q " << String (q.base (b, ProEq::q), 2); if (const int c = (int) q.base (b, ProEq::chan); c != ProEq::stereo) s << "  " << chanNames[c]; return s;
}
//------------------------------------------------------------------------------ threshold meter of the dynamic band
int EqGraph::meterBand() const { return large && q.selected >= 0 && q.bandOn (q.selected) && q.dynamic (q.selected) ? q.selected : -1; }
Rectangle<float> EqGraph::thresholdLabel() const { const auto r = thresholdBar(); return { r.getX() - 6, r.getY() - 15, 30, 11 }; }
Rectangle<float> EqGraph::cornerLabel() const { const auto p = plot(); const float x = meterBand() >= 0 ? thresholdLabel().getRight() + 10 : p.getX() + 4; return { x, p.getY() + 1, p.getRight() - (large ? 36.0f : 20.0f) - x, large ? 14.0f : 11.0f }; }      // to the right of the threshold meter when it is shown
Rectangle<float> EqGraph::thresholdBar() const { const auto p = plot(); return { p.getX() + 10, p.getY() + 30, 7, jmax (20.0f, p.getHeight() - 46) }; }
float EqGraph::thresholdY (float db) const { const auto r = thresholdBar(); return r.getBottom() - r.getHeight() * jlimit (0.0f, 1.0f, (db - meterFloor) / -meterFloor); }
bool EqGraph::overThreshold (Point<float> m) const { const int b = meterBand(); if (b < 0) return false; const auto r = thresholdBar(); return m.x > r.getX() - 8 && m.x < r.getRight() + 30 && std::abs (m.y - thresholdY (q.base (b, ProEq::thr))) < 8; }
void EqGraph::meter (Graphics& g) const
{
    const int b = meterBand(); if (b < 0) return; const auto r = thresholdBar(); const auto k = colour (b); const float y = thresholdY (q.base (b, ProEq::thr)), top = thresholdY (meterDb), dyn = q.dynUi[b].load();
    g.setColour (col::bg.withAlpha (0.75f)); g.fillRoundedRectangle (r.expanded (2), 4); g.setColour (col::track.withAlpha (0.7f)); g.fillRoundedRectangle (r, 3);
    if (meterDb > meterFloor) { g.setColour (k.withAlpha (0.55f)); g.fillRoundedRectangle (r.withTop (jmax (top, y)), 3); if (top < y) { g.setColour (k.brighter (0.25f)); g.fillRoundedRectangle (r.withTop (top).withBottom (y), 2); } }      // the part above the threshold is bright
    g.setColour (col::text); g.fillRect (r.getX() - 3, y - 0.75f, r.getWidth() + 6, 1.5f); { Path t; const float x = r.getRight() + 3; t.addTriangle (x, y, x + 6, y - 4, x + 6, y + 4); g.fillPath (t); }
    g.setFont (monoFont (9.5f)); g.drawText (String (roundToInt (q.base (b, ProEq::thr))), Rectangle<float> (r.getRight() + 11, y - 6, 24, 12), Justification::centredLeft, false);
    g.setColour (std::abs (dyn) > 0.05f ? k.interpolatedWith (col::text, 0.35f) : col::dim.interpolatedWith (col::text, 0.4f)); g.drawText (q.base (b, ProEq::ext) > 0.5f ? "SC" : "THR", thresholdLabel(), Justification::centredLeft, false);
}

//------------------------------------------------------------------------------ solo
int EqGraph::autoType (float f) { return f < 100 ? eq::lowShelf : f > 8000 ? eq::highShelf : eq::bell; }
// The range ProEq::soloPath lets through: one side of the frequency for shelf and cut, the -3 dB points of the band-pass otherwise
Range<float> EqGraph::soloZone() const
{
    const int b = q.solo; if (b < 0 || b >= ProEq::maxBands || ! bands[b].on) return {}; const auto& s = bands[b].spec; const float f = jlimit (fMin, fMax, (float) s.hz);
    if (s.type == eq::lowShelf || s.type == eq::lowCut) return { fMin, f }; if (s.type == eq::highShelf || s.type == eq::highCut) return { f, fMax };
    const float h = 0.5f / jlimit (0.5f, 12.0f, (float) s.q), r = std::sqrt (1 + h * h); return { jmax (fMin, f * (r - h)), jmin (fMax, f * (r + h)) };
}
// The range being listened to glows in the solo colour, the grid and the rest of the spectrum go dark. Curves and nodes are drawn on top
void EqGraph::listened (Graphics& g) const
{
    const auto z = soloZone(); if (z.isEmpty()) return; const auto p = plot(); const float a = xOf (z.getStart()), b = jmax (a + 2, xOf (z.getEnd())); const bool light = col::line.getPerceivedBrightness() > 0.4f;
    g.setColour (light ? Colours::black.withAlpha (0.10f) : col::line.withAlpha (0.62f)); if (a > p.getX() + 0.5f) g.fillRect (p.withRight (a)); if (b < p.getRight() - 0.5f) g.fillRect (p.withLeft (b));
    const auto k = light ? col::solo.withMultipliedSaturation (1.2f).darker (0.5f) : col::solo; const auto r = p.withLeft (a).withRight (b); if (light) { g.setColour (Colours::white.withAlpha (0.22f)); g.fillRect (r); } g.setColour (k.withAlpha (0.13f)); g.fillRect (r); g.setColour (k); g.fillRect (r.withHeight (large ? 3.0f : 2.0f)); g.setColour (k.withAlpha (0.75f)); if (a > p.getX() + 0.5f) g.fillRect (a, p.getY(), 1.0f, p.getHeight()); if (b < p.getRight() - 0.5f) g.fillRect (b - 1, p.getY(), 1.0f, p.getHeight());
    if (! large) return; const Font f (monoFont (10.0f)); const auto t = "SOLO " + String (q.solo + 1) + "   " + hzText (z.getStart()) + " - " + hzText (z.getEnd()); const float w = GlyphArrangement::getStringWidth (f, t) + 14; const Rectangle<float> tag (jlimit (p.getX() + 2, jmax (p.getX() + 2, p.getRight() - w - 2), r.getCentreX() - w * 0.5f), p.getBottom() - 19, w, 16);
    g.setColour (k); g.fillRoundedRectangle (tag, 4); g.setColour (k.getPerceivedBrightness() > 0.5f ? Colours::black.withAlpha (0.88f) : Colours::white); g.setFont (f); g.drawText (t, tag, Justification::centred, false);
}
// Next to the node under the mouse or being dragged: frequency, note, dB, Q
void EqGraph::bubble (Graphics& g, int b) const
{
    const auto p = plot(), area = p.reduced (2); const auto n = node (b); const auto text = readout (b); const Font f (monoFont (11.5f)); const float w = GlyphArrangement::getStringWidth (f, text) + 16, h = 20; float x = jlimit (area.getX(), jmax (area.getX(), area.getRight() - w), n.x - w * 0.5f), y = n.y - 20 - h; if (y < area.getY()) y = n.y + 20;
    const Rectangle<float> r (x, y, w, h); g.setColour (col::bg.withAlpha (0.92f)); g.fillRoundedRectangle (r, 5); g.setColour (colour (b).withAlpha (0.8f)); g.drawRoundedRectangle (r.reduced (0.5f), 5, 1); g.setColour (col::text); g.setFont (f); g.drawText (text, r, Justification::centred, false);
}

void EqGraph::fill (Graphics& g, int b, Rectangle<float> p, float zero) const
{
    const auto& c = bands[b]; if (! c.on || c.off || c.db.size() != hz.size()) return; const bool main = b == q.selected || b == hover || b == held; auto l = trace (c.db); if (main && c.dyn && c.limit.size() == hz.size()) { Path d; const float dash[] { 4, 3 }; PathStrokeType (1.1f).createDashedStroke (d, trace (c.limit), dash, 2); g.setColour (colour (b).withAlpha (0.65f)); g.fillPath (d); }
    auto close = [&] (Path& x) { x.lineTo (p.getRight(), zero); x.lineTo (p.getX(), zero); x.closeSubPath(); }; close (l); const auto k = c.chan == ProEq::stereo ? colour (b) : channelColour (c.chan); const bool moves = c.dyn && c.rest.size() == hz.size() && std::abs (c.spec.gain - c.still.gain) > 0.08;
    if (! moves) { g.setColour (k.withAlpha (main ? 0.26f : 0.10f)); g.fillPath (l); return; }
    // A dynamic band is working: the resting area is pale, the part between it and the current curve (the amount cut or boosted) is bright
    auto calm = trace (c.rest); close (calm); g.setColour (k.withAlpha (main ? 0.20f : 0.08f)); g.fillPath (calm); l.addPath (calm); l.setUsingNonZeroWinding (false); g.setColour (k.withAlpha (main ? 0.45f : 0.28f)); g.fillPath (l);
}
// While a dynamic band works, the bands that stand still come from a picture; a picture that changes every frame would cost more than it saves
void EqGraph::fills (Graphics& g, bool working) const
{
    const Graphics::ScopedSaveState ss (g); g.reduceClipRegion (getLocalBounds().reduced (1)); const auto p = plot(); const float zero = yOf (0);
    for (int b = 0; b < ProEq::maxBands; ++b) if (bands[b].dyn == working) fill (g, b, p, zero);
}
void EqGraph::curves (Graphics& g)
{
    if (moving > 0 && large)
    {
        Key k; k << span << mode << q.selected << hover << held << col::link << activeTheme.sources[0]; for (int b = 0; b < ProEq::maxBands; ++b) { const auto& c = bands[b]; k << (c.on && ! c.off && ! c.dyn ? 1 : 0) << c.chan; if (c.on && ! c.dyn) k << (float) c.spec.hz << (float) c.spec.gain << (float) c.spec.q << c.spec.type << c.spec.slope; }
        const bool same = k.h == restKey; restKey = k.h; if (same) resting.draw (g, getLocalBounds(), k, [this] (Graphics& c) { fills (c, false); }); else fills (g, false); fills (g, true);
    }
    else { fills (g, false); fills (g, true); }
    lines (g);
}
void EqGraph::lines (Graphics& g) const
{
    const auto p = plot(); { const Graphics::ScopedSaveState ss (g); g.reduceClipRegion (getLocalBounds().reduced (1));
        if (split && ! sum[1].empty()) { g.setColour (channelColour (sides ? ProEq::right : ProEq::side).withAlpha (0.95f)); g.strokePath (trace (sum[1]), PathStrokeType (large ? 1.6f : 1.3f, PathStrokeType::curved)); }
        if (! sum[0].empty()) { const auto l = trace (sum[0]); const auto c = split ? channelColour (sides ? ProEq::left : ProEq::mid) : col::macro.interpolatedWith (col::text, 0.35f); g.setColour (c.withAlpha (0.20f)); g.strokePath (l, PathStrokeType (large ? 5.0f : 3.8f, PathStrokeType::curved)); g.setColour (c); g.strokePath (l, PathStrokeType (large ? 2.0f : 1.6f, PathStrokeType::curved)); }
    }
    for (int b = 0; b < ProEq::maxBands; ++b)
    {
        const auto& c = bands[b]; if (! c.on) continue; const auto n = node (b); const auto k = colour (b); const bool sel = b == q.selected, hot = b == hover || b == held; const float s = large ? (sel || hot ? 9.0f : 7.5f) : (sel || hot ? 5.0f : 3.8f);
        // Range: a thin stem to a grip where the band ends up at full reduction or boost
        if (hasRangeHandle (b))
        {
            const auto h = rangeHandle (b); const bool lit = heldRange == b || (rangeHot && sel); const float dir = h.y > n.y ? 1.0f : -1.0f; g.setColour (k.withAlpha (0.55f)); g.drawLine (n.x, n.y + dir * s, n.x, h.y, 1.2f); const Rectangle<float> grip (h.x - 9, h.y - 3, 18, 6); g.setColour (col::line); g.fillRoundedRectangle (grip.expanded (1.2f), 4); g.setColour (lit ? k.interpolatedWith (col::text, 0.45f) : k); g.fillRoundedRectangle (grip, 3);
            if (lit) { const auto t = "Range " + dbText (q.base (b, ProEq::range)); const Font f (monoFont (10.5f)); const float w = GlyphArrangement::getStringWidth (f, t) + 12; const Rectangle<float> box (jlimit (p.getX() + 2, jmax (p.getX() + 2, p.getRight() - w - 2), h.x - w * 0.5f), dir > 0 ? jmin (h.y + 8, p.getBottom() - 18) : jmax (h.y - 25, p.getY()), w, 17); g.setColour (col::bg.withAlpha (0.92f)); g.fillRoundedRectangle (box, 4); g.setColour (col::text); g.setFont (f); g.drawText (t, box, Justification::centred, false); }
        }
        if (c.dyn && ! c.off) { const float y = yOf (jlimit (-span, span, (float) c.spec.gain)); g.setColour (k.withAlpha (0.8f)); g.drawLine (n.x, n.y, n.x, y, large ? 3.0f : 2.0f); g.fillEllipse (n.x - 2.5f, y - 2.5f, 5, 5); if (const float d = (float) (c.spec.gain - c.still.gain); large && std::abs (d) > 0.25f) { g.setColour (k.interpolatedWith (col::text, 0.5f)); g.setFont (monoFont (10.0f)); const bool leftOf = bar.isVisible() && sel && bar.getX() > (int) n.x; g.drawText ((d > 0 ? "+" : "") + String (d, 1), leftOf ? Rectangle<float> (n.x - s - 45, y - 6, 40, 12) : Rectangle<float> (n.x + s + 5, y - 6, 40, 12), leftOf ? Justification::centredRight : Justification::centredLeft, false); } }
        if (const float x = xOf ((float) c.spec.hz); std::abs (x - n.x) > 1.5f) { g.setColour (k.withAlpha (0.8f)); g.drawEllipse (x - 3, yOf (jlimit (-span, span, (float) c.spec.gain)) - 3, 6, 6, 1.2f); }      // where modulation puts it at the moment
        if (hot || q.solo == b) { g.setColour ((q.solo == b ? col::solo : k).withAlpha (0.32f)); g.fillEllipse (n.x - s - 4, n.y - s - 4, 2 * s + 8, 2 * s + 8); } g.setColour (col::line); g.fillEllipse (n.x - s - 1.2f, n.y - s - 1.2f, 2 * s + 2.4f, 2 * s + 2.4f); if (c.off) { g.setColour (k.withAlpha (0.7f)); g.drawEllipse (n.x - s + 0.8f, n.y - s + 0.8f, 2 * s - 1.6f, 2 * s - 1.6f, 1.4f); } else { g.setColour (k); g.fillEllipse (n.x - s, n.y - s, 2 * s, 2 * s); }
        if (sel) { g.setColour (col::text); g.drawEllipse (n.x - s, n.y - s, 2 * s, 2 * s, 1.5f); }
        if (c.chan != ProEq::stereo)
        {
            const auto cc = channelColour (c.chan); const float R = s + (large ? 3.2f : 2.0f); g.setColour (cc); g.drawEllipse (n.x - R, n.y - R, 2 * R, 2 * R, large ? 2.0f : 1.5f);
            if (large) { const Rectangle<float> tag (n.x + s * 0.55f, n.y - s - 9, 12, 12); g.setColour (cc); g.fillRoundedRectangle (tag, 3); g.setColour (cc.getPerceivedBrightness() > 0.5f ? Colours::black.withAlpha (0.85f) : Colours::white); g.setFont (monoFont (9.5f)); g.drawText (chanShort[c.chan], tag, Justification::centred, false); }
        }
        if (large) { g.setColour (c.off ? k : k.getPerceivedBrightness() > 0.5f ? Colours::black.withAlpha (0.8f) : Colours::white); g.setFont (monoFont (10.0f)); g.drawText (String (b + 1), Rectangle<float> (n.x - 10, n.y - 6, 20, 12), Justification::centred, false); }
    }
    g.setFont (monoFont (large ? 11.0f : 8.5f)); const auto info = cornerLabel(); const int b = held >= 0 ? held : hover; const bool pointed = b >= 0 && bands[b].on; if (pointed && ! large) { g.setColour (colour (b).interpolatedWith (col::text, 0.55f)); g.drawText (readout (b), info, Justification::centredLeft, true); }
    else if (split) { g.setColour (channelColour (sides ? ProEq::left : ProEq::mid)); g.drawText (sides ? "LEFT" : "MID", info, Justification::centredLeft, false); g.setColour (channelColour (sides ? ProEq::right : ProEq::side)); g.drawText (sides ? "RIGHT" : "SIDE", info.translated (large ? 38.0f : 28.0f, 0), Justification::centredLeft, false); }
    if (pointed && large) bubble (g, b);
}
void EqGraph::paint (Graphics& g)
{
    Key b; b << span << col::line << col::text << col::dim; back.draw (g, getLocalBounds(), b, [this] (Graphics& c) { still (c); }); spectrum (g); listened (g); meter (g); if (moving > 0) curves (g); else { Key k; k << rev << col::macro << col::text << col::link << activeTheme.sources[0]; fore.draw (g, getLocalBounds(), k, [this] (Graphics& c) { curves (c); }); }
    if (ghost) paintGhost (g);
}

//------------------------------------------------------------------------------ ghost band, range handle, buttons beside the node
bool EqGraph::hasRangeHandle (int b) const { return large && b == q.selected && bands[b].on && ! bands[b].off && q.dynamic (b); }
// At least 20 px away from the node, so that both can be taken hold of
Point<float> EqGraph::rangeHandle (int b) const
{
    const auto n = node (b), p = plot().getTopLeft(); const float g = q.base (b, ProEq::gain), r = q.base (b, ProEq::range), bottom = plot().getBottom() - 4; float y = jlimit (p.y + 4, bottom, yOf (g + r)); const float dir = r > 0 ? -1.0f : 1.0f;
    if ((y - n.y) * dir < 20) y = n.y + 20 * dir; if (y > bottom || y < p.y + 4) y = n.y - 20 * dir; return { n.x, y };
}
bool EqGraph::underMouse() const { if (pointerInside != nullptr) return pointerInside(); auto* c = Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); return c != nullptr && (c == this || isParentOf (c)); }
bool EqGraph::overRange (Point<float> m) const { const int b = q.selected; if (b < 0 || ! hasRangeHandle (b)) return false; const auto h = rangeHandle (b); return std::abs (m.x - h.x) < 12 && std::abs (m.y - h.y) < 7; }

String EqGraph::ghostText() const { const auto dot = String (CharPointer_UTF8 (" \xc2\xb7 ")); return hzText ((float) phantom.hz) + dot + noteText ((float) phantom.hz).upToFirstOccurrenceOf (" ", false, false) + dot + dbText (dbOf (ghostAt.y)); }
void EqGraph::unhaunt() { if (! ghost) return; ghost = grab = false; repaint(); }
// What a double-click would add here. On the curve (12 px either way) the ghost sits on it, and a drag pulls a band out of the curve
void EqGraph::haunt (Point<float> m)
{
    bool room = false; for (int b = 0; b < ProEq::maxBands && ! room; ++b) room = ! q.bandOn (b); bool crowded = bar.isVisible() && bar.getBounds().expanded (14, 34).toFloat().contains (m); for (int b = 0; b < ProEq::maxBands && large; ++b) crowded = crowded || (q.bandOn (b) && m.getDistanceFrom (node (b)) < 26);      // right beside a node the hand is after that node
    if (crowded || ! large || ! room || held >= 0 || heldThr >= 0 || heldRange >= 0 || hover >= 0 || rangeHot || ! plot().contains (m) || overThreshold (m)) { unhaunt(); return; }
    const float line = yOf (jlimit (-span, span, curveDb (m.x))); grab = std::abs (m.y - line) < 12; float y = grab ? line : m.y; if (std::abs (y - yOf (0)) < 4) y = yOf (0); ghost = true; ghostAt = { m.x, y }; phantom.hz = hzOf (m.x); phantom.type = autoType ((float) phantom.hz); phantom.q = phantom.type == eq::bell ? 1 : 0.707; phantom.gain = grab ? 0 : dbOf (y); phantomDb.clear();      // the preview curve is worked out when it is drawn
    // While the graph moves anyway the ghost goes along with its next frame: a mouse sends far more events than there are frames
    if (! frozen && (analyzer > 0 || sideOn || moving > 0)) ghostMoved = true; else repaint();
}
void EqGraph::paintGhost (Graphics& g)
{
    int next = 0; while (next < ProEq::maxBands - 1 && q.bandOn (next)) ++next; const auto k = colour (next); const auto p = plot(); const float s = 7.5f;
    if (! grab && phantomDb.size() != hz.size()) response (phantom, phantomDb); if (! grab) { const Graphics::ScopedSaveState ss (g); g.reduceClipRegion (p.getSmallestIntegerContainer()); const int n = (int) phantomDb.size(); const float dx = p.getWidth() / (float) jmax (1, n - 1); auto y = [&] (int i) { return yOf (jlimit (-2 * span, 2 * span, phantomDb[(size_t) i])); }; g.setColour (k.withAlpha (0.65f)); for (int i = 0; i + 6 < n; i += 10) g.drawLine (p.getX() + (float) i * dx, y (i), p.getX() + (float) (i + 6) * dx, y (i + 6), 1.2f); }      // single lines: a dashed path would be cut into triangles again for every frame
    const Rectangle<float> dot (ghostAt.x - s, ghostAt.y - s, 2 * s, 2 * s); g.setColour (k.withAlpha (grab ? 0.5f : 0.35f)); g.fillEllipse (dot); g.setColour (k.withAlpha (0.9f)); g.drawEllipse (dot, 1.3f); if (grab) { g.setColour (col::text.withAlpha (0.9f)); g.fillRect (ghostAt.x - 3.5f, ghostAt.y - 0.6f, 7.0f, 1.2f); g.fillRect (ghostAt.x - 0.6f, ghostAt.y - 3.5f, 1.2f, 7.0f); }
    const auto text = ghostText(); const Font f (monoFont (10.5f)); const float w = GlyphArrangement::getStringWidth (f, text) + 12; float y = ghostAt.y - s - 23; if (y < p.getY()) y = ghostAt.y + s + 6; const Rectangle<float> box (jlimit (p.getX() + 2, jmax (p.getX() + 2, p.getRight() - w - 2), ghostAt.x - w * 0.5f), y, w, 17);
    g.setColour (col::bg.withAlpha (0.82f)); g.fillRoundedRectangle (box, 4); g.setColour (col::text.withAlpha (0.85f)); g.setFont (f); g.drawText (text, box, Justification::centred, false);
}

EqGraph::NodeBar::NodeBar (EqGraph& g) : graph (g)
{
    for (auto* b : { &on, &solo, &dyn, &remove }) addAndMakeVisible (*b); auto flip = [this] (int field) { auto& e = graph; const int b = e.q.selected; if (b < 0 || ! e.q.bandOn (b)) return; auto& p = e.q.param (b, field); p.setByUser (p.base >= 0.5f ? 0.0f : 1.0f); e.ui.rack.commit(); e.refresh(); };
    on.onClick = [flip] { flip (ProEq::byp); }; dyn.onClick = [flip] { flip (ProEq::dyn); }; solo.onClick = [this] { graph.toggleSolo(); }; remove.onClick = [this] { graph.removeBand (graph.q.selected); };
}
void EqGraph::NodeBar::resized() { auto r = getLocalBounds().reduced (1); for (auto* b : { &on, &solo, &dyn, &remove }) b->setBounds (r.removeFromLeft (20)); }
void EqGraph::NodeBar::paint (Graphics& g) { const auto r = getLocalBounds().toFloat(); g.setColour (col::bg.withAlpha (0.92f)); g.fillRoundedRectangle (r, 6); g.setColour (EqGraph::colour (jmax (0, graph.q.selected)).withAlpha (0.7f)); g.drawRoundedRectangle (r.reduced (0.5f), 6, 1); }
void EqGraph::NodeBar::sync()
{
    auto& e = graph.q; const int b = e.selected; if (b < 0) return; const auto k = EqGraph::colour (b); auto set = [] (IconButton& i, bool v, Colour c) { if (i.onColour != c) { i.onColour = c; i.repaint(); } i.setToggleState (v, dontSendNotification); }; set (on, ! e.bypassed (b), k); set (solo, e.solo == b, col::solo); set (dyn, e.dynamic (b), k); dyn.setEnabled (eq::canMove ((int) e.base (b, ProEq::type)));
}
// Shown while the mouse is close to the selected node, on the side where no other node is in the way
void EqGraph::placeBar()
{
    const int b = q.selected; if (nearNode && ! underMouse()) nearNode = false; if (! large || b < 0 || ! q.bandOn (b) || held >= 0 || heldRange >= 0 || heldThr >= 0 || ! nearNode) { if (bar.isVisible()) bar.setVisible (false); return; }
    const auto n = node (b); const auto area = plot().getSmallestIntegerContainer(); Rectangle<int> best; for (int side = 0; side < 4; ++side)
    {
        const Rectangle<int> r (side % 2 == 0 ? (int) n.x + 16 : (int) n.x - 16 - NodeBar::w, side < 2 ? (int) n.y - NodeBar::h / 2 : (int) n.y + 14, NodeBar::w, NodeBar::h); if (r.getX() < area.getX() || r.getRight() > area.getRight()) continue; const auto fit = r.constrainedWithin (area); if (best.isEmpty()) best = fit;
        bool clear = true; for (int o = 0; o < ProEq::maxBands; ++o) if (o != b && q.bandOn (o)) clear = clear && ! fit.expanded (8).toFloat().contains (node (o)); if (clear) { best = fit; break; }
    }
    bar.sync(); if (bar.getBounds() != best) bar.setBounds (best); if (! bar.isVisible()) bar.setVisible (true);
}

//============================================================================== editing
void EqGraph::set (int b, int f, float v) { q.param (b, f).setBase (q.param (b, f).def.toNorm (v)); }
int EqGraph::addBand (int type, float f, float g)
{
    for (int b = 0; b < ProEq::maxBands; ++b) if (! q.bandOn (b)) { for (int k = 1; k < ProEq::numFields; ++k) { auto& p = q.param (b, k); p.setBase (p.defaultNorm()); } set (b, ProEq::type, (float) type); set (b, ProEq::freq, f); set (b, ProEq::gain, eq::hasGain (type) ? g : 0.0f); if (eq::isCut (type) || type == eq::lowShelf || type == eq::highShelf || type == eq::tilt) set (b, ProEq::q, 0.707f); else if (type == eq::notch) set (b, ProEq::q, 4); set (b, ProEq::on, 1); q.selected = b; justMade = true; nearNode = false; refresh(); return b; }
    return -1;
}
void EqGraph::removeBand (int b)
{
    if (! q.bandOn (b)) return; drop(); if (q.solo == b) q.solo = -1; set (b, ProEq::on, 0); const auto id = "b" + String (b + 1) + "_"; std::vector<Connection::Ptr> gone; for (auto* c : ui.rack.getConnections()) if (c->target == q.id && c->param.startsWith (id)) gone.push_back (c); for (auto& c : gone) ui.rack.disconnect (c.get());
    for (int k = 0; k < ProEq::numFields; ++k) { auto& p = q.param (b, k); if (p.hostSlot >= 0) ui.rack.clearHostSlot (p.hostSlot); if (k != ProEq::on) p.setBase (p.defaultNorm()); } if (q.selected == b) { q.selected = -1; for (int k = 0; k < ProEq::maxBands; ++k) if (q.bandOn (k)) q.selected = k; } hover = -1; ui.rack.commit(); refresh();
}
void EqGraph::setHover (int b) { if (b == hover) return; hover = b; setMouseCursor (b >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor); refresh(); }
void EqGraph::mouseMove (const MouseEvent& e)
{
    const int b = hitAt (e.position); if (large) { const bool r = b < 0 && overRange (e.position); if (r != rangeHot) { rangeHot = r; refresh(); } const int s = q.selected; const float far = s >= 0 && q.bandOn (s) ? e.position.getDistanceFrom (node (s)) : 1.0e6f; if (far >= 60) justMade = false; const bool close = ! justMade && far < (nearNode ? 60.0f : 30.0f); if (close != nearNode) { nearNode = close; placeBar(); } }
    setHover (b); haunt (e.position); if (b < 0) setMouseCursor (rangeHot || overThreshold (e.position) ? MouseCursor::UpDownResizeCursor : ghostGrabs() ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}
void EqGraph::toggleSolo() { const int b = q.selected; if (b < 0 || ! q.bandOn (b)) return; q.solo = q.solo == b ? -1 : b; refresh(); }
void EqGraph::mouseExit (const MouseEvent&) { setHover (-1); rangeHot = false; unhaunt(); }
void EqGraph::drop()
{
    pulling = false; if (listening) { listening = false; q.solo = soloWas; } if (heldRange >= 0) { q.param (heldRange, ProEq::range).gesture (false); heldRange = -1; } if (heldThr >= 0) { q.param (heldThr, ProEq::thr).gesture (false); heldThr = -1; } if (held < 0) return;
     q.param (held, ProEq::freq).gesture (false); q.param (held, ProEq::gain).gesture (false); held = -1;
}
void EqGraph::grip (int b, Point<float> from) { held = b; at = node (b); last = from; q.param (b, ProEq::freq).gesture (true); q.param (b, ProEq::gain).gesture (true); }
// Second press of a double-click: adds a band on an empty spot (keep holding to drag), resets the gain on a node. The undo step comes with mouseUp
void EqGraph::mouseDown (const MouseEvent& e)
{
    drop(); int b = hitAt (e.position); if (b < 0) haunt (e.position); const bool onCurve = ghostGrabs(); unhaunt(); if (b < 0 && ! e.mods.isPopupMenu() && overRange (e.position)) { heldRange = q.selected; at = { 0, yOf (q.base (heldRange, ProEq::gain) + q.base (heldRange, ProEq::range)) }; last = e.position; q.param (heldRange, ProEq::range).gesture (true); refresh(); return; }
    if (b >= 0) justMade = false; if (e.getNumberOfClicks() == 2 && ! e.mods.isPopupMenu())
    {
        if (b >= 0) { q.selected = b; set (b, ProEq::gain, 0); ui.rack.commit(); refresh(); return; }
        if (plot().expanded (4).contains (e.position)) { float d = dbOf (e.position.y); if (std::abs (yOf (d) - yOf (0)) < 4) d = 0; const float f = hzOf (e.position.x); b = hover = addBand (autoType (f), f, jlimit (-30.0f, 30.0f, d)); }
    }
    if (b < 0 && ! e.mods.isPopupMenu() && overThreshold (e.position)) { heldThr = meterBand(); at = { 0, thresholdY (q.base (heldThr, ProEq::thr)) }; last = e.position; q.param (heldThr, ProEq::thr).gesture (true); return; }
    if (b >= 0 && e.mods.isAltDown() && ! e.mods.isPopupMenu()) { listening = true; soloWas = q.solo; q.solo = b; }      // returns to its old state when released
    if (b >= 0) q.selected = b; if (e.mods.isPopupMenu()) { refresh(); (b >= 0 ? bandMenu (b) : emptyMenu (e.position)).showMenuAsync (PopupMenu::Options()); return; }
    if (b >= 0) grip (b, e.position); else if (onCurve) { pulling = true; pullFrom = e.position; } refresh();      // a click alone adds nothing: the band appears once the curve is dragged
}
void EqGraph::mouseDrag (const MouseEvent& e)
{
    if (pulling && e.position.getDistanceFrom (pullFrom) >= 2) { pulling = false; const float f = hzOf (pullFrom.x); if (const int b = addBand (autoType (f), f, 0); b >= 0) grip (b, pullFrom); }
    if (heldRange >= 0) { at.y += (e.position.y - last.y) * (e.mods.isShiftDown() ? 0.15f : 1.0f); last = e.position; const float r = dbOf (at.y) - q.base (heldRange, ProEq::gain); set (heldRange, ProEq::range, std::abs (r) < 0.25f ? 0.0f : jlimit (-30.0f, 30.0f, r)); refresh(); return; }
    if (heldThr >= 0) { const auto r = thresholdBar(); at.y += (e.position.y - last.y) * (e.mods.isShiftDown() ? 0.15f : 1.0f); last = e.position; set (heldThr, ProEq::thr, jlimit (meterFloor, 0.0f, meterFloor * (1 + (at.y - r.getBottom()) / r.getHeight()))); refresh(); return; }
    if (held < 0) return; const bool fine = e.mods.isShiftDown(); at += (e.position - last) * (fine ? 0.15f : 1.0f); last = e.position; auto& f = q.param (held, ProEq::freq); f.setBase (f.def.toNorm (hzOf (at.x)));
    if (eq::hasGain ((int) q.base (held, ProEq::type))) { const float d = dbOf (at.y); set (held, ProEq::gain, ! fine && std::abs (yOf (d) - yOf (0)) < 2.5f ? 0.0f : d); } refresh();
}
void EqGraph::mouseUp (const MouseEvent& e) { pulling = false; if (held < 0 && heldThr < 0 && heldRange < 0) { if (hitAt (e.position) < 0 && ! e.mods.isPopupMenu()) haunt (e.position); return; } nearNode = large && ! justMade; drop(); ui.rack.commit(); refresh(); }

void EqGraph::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const int b = held >= 0 ? held : hover >= 0 ? hover : large && q.selected >= 0 && q.bandOn (q.selected) ? q.selected : -1; if (b < 0) { Component::mouseWheelMove (e, w); return; } if (w.isInertial) return;
    auto& p = q.param (b, ProEq::q); p.setByUser (p.base + jlimit (-0.4f, 0.4f, w.deltaY) * (e.mods.isShiftDown() ? 0.03f : 0.16f)); wheelIdle = 15; refresh();
}

PopupMenu EqGraph::bandMenu (int b)
{
    PopupMenu m, types, chans, slopes; const Component::SafePointer<EqGraph> s (this); const int t = (int) q.base (b, ProEq::type), c = (int) q.base (b, ProEq::chan); auto put = [s, b] (int f, float v) { return [s, b, f, v] { if (s) { s->q.param (b, f).setByUser (s->q.param (b, f).def.toNorm (v)); s->ui.rack.commit(); s->refresh(); } }; };
    m.addSectionHeader ("Band " + String (b + 1)); for (int i = 0; i < eq::numTypes; ++i) types.addItem (typeNames[i], true, i == t, put (ProEq::type, (float) i)); m.addSubMenu ("Type", types); if (eq::isCut (t)) { for (int i = 0; i < 3; ++i) slopes.addItem (String (ProEq::slopeDb (i)) + " dB/oct", true, i == (int) q.base (b, ProEq::slope), put (ProEq::slope, (float) i)); m.addSubMenu ("Slope", slopes); }
    for (int i = 0; i < 5; ++i) chans.addItem (chanNames[i], true, i == c, put (ProEq::chan, (float) i)); m.addSubMenu ("Channel", chans); m.addSeparator(); m.addItem ("Dynamic", eq::canMove (t), q.dynamic (b), put (ProEq::dyn, q.base (b, ProEq::dyn) > 0.5f ? 0.0f : 1.0f)); if (q.dynamic (b)) { PopupMenu r; for (int d : { -18, -12, -9, -6, -3, 3, 6, 9, 12 }) r.addItem (dbText ((float) d), true, std::abs (q.base (b, ProEq::range) - (float) d) < 0.05f, put (ProEq::range, (float) d)); m.addSubMenu ("Dynamic Range", r); m.addItem ("Trigger from sidechain", true, q.base (b, ProEq::ext) > 0.5f, put (ProEq::ext, q.base (b, ProEq::ext) > 0.5f ? 0.0f : 1.0f));
        if (q.base (b, ProEq::ext) > 0.5f) { const bool band = q.base (b, ProEq::scBand) > 0.5f; PopupMenu l; const auto& d = q.param (b, ProEq::scBand).def; for (int i = 0; i < 2; ++i) l.addItem (d.choiceHints[i], true, band == (i == 1), put (ProEq::scBand, (float) i)); m.addSubMenu ("Sidechain listens to", l); }
        m.addItem ("Auto Release", true, q.base (b, ProEq::relAuto) > 0.5f, put (ProEq::relAuto, q.base (b, ProEq::relAuto) > 0.5f ? 0.0f : 1.0f)); if (q.base (b, ProEq::since26) < 0.5f) m.addItem ("Fast detector, release from 1 ms (made before v2.6)", [s, b] { if (s) { s->q.modernise (b); s->ui.rack.commit(); s->refresh(); } }); }
    m.addItem ("Bypass band", true, q.bypassed (b), put (ProEq::byp, q.bypassed (b) ? 0.0f : 1.0f)); m.addItem ("Solo", true, q.solo == b, [s, b] { if (s) { s->q.solo = s->q.solo == b ? -1 : b; s->refresh(); } }); if (eq::hasGain (t)) m.addItem ("Reset gain", put (ProEq::gain, 0)); if (! large) m.addItem ("Edit band...", [s, b] { if (s) { s->q.selected = b; if (s->ui.expand) s->ui.expand (&s->q); } }); m.addSeparator(); m.addItem ("Delete band", [s, b] { if (s) s->removeBand (b); }); return m;
}
PopupMenu EqGraph::spectrumMenu()
{
    PopupMenu m; const Component::SafePointer<EqGraph> s (this); auto pick = [s] (std::atomic<int>& v, int i) { return [s, &v, i] { if (s) { v = i; s->frozen = false; s->ui.rack.commit(); s->repaint(); } }; };
    const std::pair<const char*, int> kinds[] { { "Off", 0 }, { "Post (output)", 1 }, { "Pre (input)", 3 }, { "Pre + Post", 2 } }; for (auto& k : kinds) m.addItem (k.first, true, q.analyzer == k.second, pick (q.analyzer, k.second)); m.addSeparator(); for (int i = 0; i < 3; ++i) m.addItem (tiltNames[i], q.analyzer != 0 || q.showSide, q.tilt == i, pick (q.tilt, i)); m.addSeparator();
    m.addItem ("Sidechain", true, q.showSide || (q.analyzer != 0 && q.listensToSide()), [s] { if (s) { s->q.showSide = ! s->q.showSide; s->frozen = false; s->ui.rack.commit(); s->repaint(); } }); if (large) m.addItem ("Freeze", q.analyzer != 0 || q.showSide, frozen, [s] { if (s) s->frozen = ! s->frozen; }); return m;
}
PopupMenu EqGraph::emptyMenu (Point<float> p)
{
    PopupMenu m, add, phase; const Component::SafePointer<EqGraph> s (this); int used = 0; for (int b = 0; b < ProEq::maxBands; ++b) used += q.bandOn (b) ? 1 : 0; const float f = hzOf (p.x), d = dbOf (p.y);
    for (int i = 0; i < eq::numTypes; ++i) add.addItem (typeNames[i], [s, i, f, d] { if (s) { s->addBand (i, f, d); s->ui.rack.commit(); } }); m.addSubMenu ("Add band", add, used < ProEq::maxBands); m.addSeparator();
    for (int i = 0; i < 3; ++i) phase.addItem (q.params[ProEq::phase]->def.choices[i], true, q.mode() == i, [s, i] { if (s) { auto& x = *s->q.params[ProEq::phase]; x.setByUser (x.def.toNorm ((float) i)); s->ui.rack.commit(); } }); m.addSubMenu ("Phase", phase);
    m.addSubMenu ("Spectrum", spectrumMenu()); m.addSeparator();
    m.addItem ("Delete all bands", used > 0, false, [s] { if (s) for (int b = 0; b < ProEq::maxBands; ++b) s->removeBand (b); }); if (! large) m.addItem ("Open large editor", [s] { if (s && s->ui.expand) s->ui.expand (&s->q); }); return m;
}

//============================================================================== card
ProEqView::ProEqView (Ui& u, ProEq& e) : graph (u, e, false) { addAndMakeVisible (graph); addAndMakeVisible (expand); expand.onClick = [&u, &e] { if (u.expand) u.expand (&e); }; }
void ProEqView::resized() { graph.setBounds (getLocalBounds()); expand.setBounds (getWidth() - 20, 2, 18, 18); }

//============================================================================== large editor
ProEqEditor::ProEqEditor (Ui& u, Module::Ptr m) : ModuleEditor (u, m), graph (u, static_cast<ProEq&> (*m), true), q (static_cast<ProEq&> (*m))
{
    addAndMakeVisible (graph); addAndMakeVisible (analyzer); addAndMakeVisible (add); addChildComponent (solo); addChildComponent (remove); analyzer.setTooltip ("Spectrum: input (Pre), output (Post), sidechain, tilt and Freeze"); analyzer.onClick = [this] { graph.spectrumMenu().showMenuAsync (PopupMenu::Options().withTargetComponent (analyzer)); }; add.setButtonText ("+ Band"); add.setTooltip ("Add a bell band (up to 12)"); add.onClick = [this] { graph.addBand (eq::bell, 1000, 0); ui.rack.commit(); };
    solo.onClick = [this] { graph.toggleSolo(); }; remove.onClick = [this] { if (q.selected >= 0) graph.removeBand (q.selected); }; for (auto i : { ProEq::phase, ProEq::res, ProEq::out, ProEq::autoGain }) { auto* c = globals.add (new ParamControl (ui, &q, q.params[i])); c->accent = col::category ("Filter"); addChildComponent (c); } if (q.selected < 0) for (int b = ProEq::maxBands; --b >= 0;) if (q.bandOn (b)) q.selected = b; rebuild();
}
int ProEqEditor::state() const { const int b = q.selected; if (b < 0 || ! q.bandOn (b)) return q.mode(); int s = (b + 1) * 10 + (int) q.base (b, ProEq::type); for (int f : { ProEq::dyn, ProEq::ext }) s = s * 2 + (q.base (b, f) > 0.5f ? 1 : 0); return s * 4 + q.mode(); }
void ProEqEditor::rebuild()
{
    shown = state(); release = nullptr; controls.clear(); const int b = q.selected; const bool on = b >= 0 && q.bandOn (b); solo.setVisible (on); remove.setVisible (on); if (on)
    {
        const int t = (int) q.base (b, ProEq::type); std::vector<int> f { ProEq::type, ProEq::freq }; if (eq::hasGain (t)) f.push_back (ProEq::gain); if (t != eq::tilt) f.push_back (ProEq::q); if (eq::isCut (t)) f.push_back (ProEq::slope); f.push_back (ProEq::chan); if (eq::canMove (t)) { f.push_back (ProEq::dyn); if (q.base (b, ProEq::dyn) > 0.5f) { f.push_back (ProEq::ext); if (q.base (b, ProEq::ext) > 0.5f) f.push_back (ProEq::scBand); for (int x : { ProEq::thr, ProEq::range, ProEq::att, ProEq::relAuto, ProEq::rel }) f.push_back (x); } }
        for (int x : f) { auto* c = controls.add (new ParamControl (ui, &q, &q.param (b, x))); c->accent = EqGraph::colour (b); addAndMakeVisible (c); if (x == ProEq::rel) release = c; }
    }
    resized(); repaint();
}
void ProEqEditor::update()
{
    if (state() != shown) rebuild(); graph.refresh(); /* Auto Release sets the time itself */ if (release != nullptr) { const bool manual = q.base (jmax (0, q.selected), ProEq::relAuto) < 0.5f; if (release->isEnabled() != manual) { release->setEnabled (manual); release->setAlpha (manual ? 1.0f : 0.35f); } } solo.setToggleState (q.solo >= 0 && q.solo == q.selected, dontSendNotification); const char* n[] { "Spectrum: off", "Spectrum: Post", "Spectrum: Pre + Post", "Spectrum: Pre" }; analyzer.setButtonText (graph.frozen ? "Spectrum: frozen" : q.analyzer == 0 && q.showSide ? "Spectrum: Sidechain" : n[jlimit (0, 3, q.analyzer.load())]);
}
bool ProEqEditor::shortcut (const KeyPress& k)
{
    if (k.getModifiers().isAnyModifierKeyDown()) return false; const int c = CharacterFunctions::toLowerCase ((juce_wchar) k.getKeyCode()); if (c == 's' && q.selected >= 0 && q.bandOn (q.selected)) { graph.toggleSolo(); return true; } return false;
}
String ProEqEditor::info() const { const int m = q.mode(), n = q.latency(); return q.liveNow() ? "Live: Linear plays as Natural Phase, no latency" : m == ProEq::linear ? "Linear Phase, " + String (n) + " samples" : m == ProEq::natural ? "Natural Phase, no latency" : "Zero Latency"; }
void ProEqEditor::layout (Rectangle<int> h, Rectangle<int> r)
{
    add.setBounds (h.removeFromRight (64).reduced (2, 3)); analyzer.setBounds (h.removeFromRight (148).reduced (2, 3)); auto row = r.removeFromBottom (64).withTrimmedTop (4); graph.setBounds (r); const bool wide = getWidth() >= 940; int n = 0; for (int i = 0; i < globals.size(); ++i) { const bool on = wide && (i != 1 || q.mode() == ProEq::linear); globals[i]->setVisible (on); if (on) ++n; } const int w = jlimit (48, 72, (row.getWidth() - 60) / jmax (1, n + (controls.isEmpty() ? 6 : controls.size())));
    for (auto* c : globals) if (c->isVisible()) c->setBounds (row.removeFromLeft (w)); if (n > 0) row.removeFromLeft (8); chip = row.removeFromLeft (44); solo.setBounds (chip.getX() + 1, chip.getBottom() - 24, 20, 20); remove.setBounds (chip.getX() + 22, chip.getBottom() - 24, 20, 20); for (auto* c : controls) c->setBounds (row.removeFromLeft (w));
}
void ProEqEditor::paint (Graphics& g)
{
    ModuleEditor::paint (g); if (controls.isEmpty()) { g.setColour (col::dim); g.setFont (uiFont (13)); g.drawText ("Drag the curve or double-click the graph to add a band.", chip.withWidth (getWidth() - chip.getX()).translated (8, 0), Justification::centredLeft); return; }
    if (globals[0]->isVisible()) { g.setColour (col::track.withAlpha (0.5f)); g.fillRect (chip.getX() - 5, chip.getY() + 6, 1, chip.getHeight() - 12); } const auto c = Rectangle<float> ((float) chip.getCentreX() - 10, (float) chip.getY() + 5, 20, 20); g.setColour (EqGraph::colour (q.selected)); g.fillEllipse (c); g.setColour (EqGraph::colour (q.selected).getPerceivedBrightness() > 0.5f ? Colours::black.withAlpha (0.8f) : Colours::white); g.setFont (uiFont (12.5f, true)); g.drawText (String (q.selected + 1), c, Justification::centred, false);
}
