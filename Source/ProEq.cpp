#include "ProEq.h"
#include "ValueText.h"

using namespace dsp;

ProEq::ProEq()
{
    add (P::choice ("phase", "Phase", { "Zero Latency", "Natural Phase", "Linear Phase" }, natural).fixed()); add (P::choice ("res", "Resolution", { "Low", "Medium", "High" }, 1).cond ("phase", linear).fixed());
    add (P::lin ("out", "Output", -24, 24, 0, "dB")); add (P::toggle ("ag", "Auto Gain", false));
    for (int b = 0; b < maxBands; ++b)
    {
        const auto id = "b" + juce::String (b + 1) + "_", nm = "Band " + juce::String (b + 1) + " "; auto put = [&] (ParamDef d) { d.brief = d.name; d.id = id + d.id; d.name = nm + d.name; add (d.hide()); };
        put (P::toggle ("on", "On", false)); put (P::choice ("type", "Type", { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Tilt" }, 0)); put (P::log ("freq", "Freq", 20, 20000, 1000, "Hz")); put (P::lin ("gain", "Gain", -30, 30, 0, "dB")); put (P::log ("q", "Q", 0.1f, 40, 1));
        put (P::choice ("slope", "Slope", { "12 dB", "24 dB", "48 dB" }, 1)); put (P::choice ("chan", "Channel", { "Stereo", "Mid", "Side", "Left", "Right" }, 0)); put (P::toggle ("dyn", "Dynamic", false)); put (P::lin ("thr", "Threshold", -60, 0, -24, "dB")); put (P::lin ("range", "Range", -30, 30, -6, "dB"));
        put (P::log ("att", "Attack", 0.1f, 200, 10, "ms"));
        {
            // One knob, two ranges: a band of an older project keeps 5..2000 ms for the same saved position
            auto now = [this, b] { return param (b, since26).base.load() >= 0.5f; }; auto d = P::log ("rel", "Release", 1, 2000, 120, "ms");
            d.textFn = [now] (float n) { const float t = releaseMs (n, now()); return t >= 1000 ? juce::String (t / 1000, 2) + " s" : fixedText (t, t < 10 ? 2 : 0) + " ms"; };
            d.parseFn = [now] (const juce::String& text) -> std::optional<float> { const auto x = ValueText::quantity (text); if (! x || (x->unit != ValueText::Unit::none && x->unit != ValueText::Unit::ms)) return {}; return releaseNorm ((float) x->value, now()); };
            d.defaultFn = [now] { return releaseNorm (120, now()); }; put (d);
        }
        put (P::choice ("ext", "Trigger", { "Internal", "Sidechain" }, 0));
        put (P::toggle ("ra", "Auto Rel", true).fixed()); { auto c = P::choice ("scm", "SC Listen", { "Full", "Band" }, 0).fixed(); c.choiceHints = { "Full: any sidechain hit moves the band", "Band: only what the sidechain has around the band's frequency" }; put (c); } put (P::toggle ("det", "Fast Detector", true).fixed()); put (P::toggle ("byp", "Bypass", false).fixed());
    }
}

eq::Spec ProEq::spec (int b, bool withMod) const
{
    auto x = [&] (int f) { return withMod ? live (b, f) : base (b, f); }; eq::Spec s; s.type = (int) x (type); s.hz = x (freq); s.gain = eq::hasGain (s.type) ? x (gain) : 0.0f; s.q = x (q); s.slope = (int) x (slope); return s;
}
void ProEq::saveExtra (juce::ValueTree& t) const { if (analyzer != 2) t.setProperty ("an", analyzer.load(), nullptr); if (tilt != 2) t.setProperty ("tilt", tilt.load(), nullptr); if (showSide) t.setProperty ("anSide", true, nullptr); }
void ProEq::loadExtra (const juce::ValueTree& t) { analyzer = juce::jlimit (0, 3, (int) t.getProperty ("an", 2)); tilt = juce::jlimit (0, 2, (int) t.getProperty ("tilt", 2)); showSide = (bool) t.getProperty ("anSide", false); }
void ProEq::modernise (int b)
{
    auto &gate = param (b, since26), &r = param (b, rel); if (gate.base >= 0.5f) return;
    const float ms = releaseMs (r.base, false); gate.setBase (1); r.setBase (releaseNorm (ms, true));
}

void ProEq::init() { ag.prepare (sr); fadeStep = 1.0f / (0.008f * (float) sr); lin = nullptr; }
void ProEq::clear() { for (auto& b : bands) b = {}; gainOut.reset(); ag.reset(); soloBand = -1; busy = 0; soloFade = 0; for (auto& x : ss) x.reset(); for (auto& d : dynUi) d = 0; cold = true; if (lin != nullptr) lin->clear(); }

//============================================================================== Linear Phase engine
ProEq::Linear::Linear (double sr, int half, int block) : fir (sr, half, block, 2 + maxBands) { dry.setLength (fir.latency()); side.setLength (fir.latency()); main.resize ((size_t) block); for (auto& m : move) m.resize ((size_t) block); }

void ProEq::Linear::clear() { fir.reset(); dry.reset(); side.reset(); std::fill (main.begin(), main.end(), FirBank::C()); for (auto& m : move) std::fill (m.begin(), m.end(), FirBank::C()); }

ModuleConfig::Ptr ProEq::makeConfig (double rate)
{
    const int k = config(), s = rate > 150000 ? 2 : rate > 75000 ? 1 : 0; auto* L = new Linear (rate, juce::jmin (8192, (512 << k) << s), 512 << s);
    for (int b = 0; b < maxBands; ++b) { auto& w = L->want[(size_t) b]; w.on = bandOn (b) && ! bypassed (b); w.dyn = dynamic (b); w.chan = (int) base (b, chan); w.range = base (b, range); w.s = spec (b, false); } L->fir.designAll (*L); return L;
}
void ProEq::adopt (ModuleConfig* c) { auto* L = static_cast<Linear*> (c); if (L == lin) return; lin = L; const auto s = solo.load(); clear(); solo = s; }

bool ProEq::Linear::isZero (int f) const
{
    if (f == 0) return false; if (f == 1) { for (auto& s : frozen) if (s.on && s.chan != stereo) return false; return true; } const auto& s = frozen[(size_t) f - 2]; return ! s.on || ! s.dyn;
}
bool ProEq::Linear::aim (int b, const Slot& s)
{
    auto& w = want[(size_t) b]; if (w == s) return false; const bool same = w.on == s.on && w.chan == s.chan && w.s == s.s; w = s; if (same) { fir.request (2 + b); return true; }      // only a Dynamic setting changed
    fir.request (0); fir.request (1); for (int k = 0; k < maxBands; ++k) if (want[(size_t) k].on && want[(size_t) k].dyn) fir.request (2 + k); fir.request (2 + b); return true;
}
// At each frequency the bands are a 2x2 (L, R) matrix; their product splits into a common (P) and a difference (Q) filter
void ProEq::Linear::response (int f, const float* hz, FirBank::C* out, int n) const
{
    float a[512], b[512], c[512], d[512], h[512]; const bool matrix = ! isZero (1); std::fill (a, a + n, 1.0f); std::fill (d, d + n, 1.0f); std::fill (b, b + n, 0.0f); std::fill (c, c + n, 0.0f);
    for (auto& s : frozen)
    {
        if (! s.on) continue; eq::analog (s.s, hz, h, n);
        switch (matrix ? s.chan : stereo)
        {
            case stereo: if (! matrix) { for (int i = 0; i < n; ++i) a[i] *= h[i]; break; } for (int i = 0; i < n; ++i) { a[i] *= h[i]; b[i] *= h[i]; c[i] *= h[i]; d[i] *= h[i]; } break;
            case left:   for (int i = 0; i < n; ++i) { a[i] *= h[i]; b[i] *= h[i]; } break;
            case right:  for (int i = 0; i < n; ++i) { c[i] *= h[i]; d[i] *= h[i]; } break;
            default:     { const float sg = s.chan == mid ? 1.0f : -1.0f; for (int i = 0; i < n; ++i) { const float u = 0.5f * (h[i] + 1), v = 0.5f * (h[i] - 1) * sg, A = a[i], B = b[i]; a[i] = u * A + v * c[i]; b[i] = u * B + v * d[i]; c[i] = v * A + u * c[i]; d[i] = v * B + u * d[i]; } } break;
        }
    }
    if (! matrix) std::copy (a, a + n, d);
    if (f == 0) { for (int i = 0; i < n; ++i) out[i] = { 0.5f * (a[i] + d[i]), 0.5f * (c[i] - b[i]) }; return; }
    if (f == 1) { for (int i = 0; i < n; ++i) out[i] = { 0.5f * (a[i] - d[i]), 0.5f * (c[i] + b[i]) }; return; }
    // Shape of a dynamic band: its curve at full Range, scaled to 1 at the centre. Output = common + (gain - 1) x shape
    auto s = frozen[(size_t) f - 2]; const float r = std::abs (s.range) < 0.5f ? (s.range < 0 ? -0.5f : 0.5f) : s.range, k = 1.0f / (std::pow (10.0f, r * 0.05f) - 1); s.s.gain = r; eq::analog (s.s, hz, h, n); for (int i = 0; i < n; ++i) out[i] = (h[i] - 1) * k * 0.5f * (a[i] + d[i]);
}

//============================================================================== band
void ProEq::read (Band& B, int b)
{
    bool same = B.read; for (int f = 0; f < numFields; ++f) { const float x = param (b, f).eff; if (! juce::exactlyEqual (x, B.raw[f])) { B.raw[f] = x; same = false; } } if (same) return;
    B.read = true; auto& s = B.slot; const int i = index (b, 0); s.on = Node::on (i + on) && ! Node::on (i + byp); if (! s.on) return; s.s.type = ch (i + type); s.s.hz = v (i + freq); s.s.gain = eq::hasGain (s.s.type) ? v (i + gain) : 0.0f; s.s.q = v (i + q); s.s.slope = ch (i + slope); s.chan = ch (i + chan); s.dyn = Node::on (i + dyn) && eq::canMove (s.s.type); s.range = v (i + range);
    B.fresh = Node::on (i + since26) || Node::on (i + relAuto) || (ch (i + ext) == 1 && ch (i + scBand) == 0); if (B.fresh && s.dyn) readFollower (B, b);
    B.ext = ch (i + ext) == 1; B.thr = v (i + thr); B.att = timeCoef (v (i + att), sr); B.rel = timeCoef (releaseMs (param (b, rel).eff, false), sr); B.dc.set (tanHz ((float) s.s.hz, sr), 1.0f / juce::jlimit (0.3f, 12.0f, (float) s.s.q));
}

void ProEq::readFollower (Band& B, int b)
{
    const int i = index (b, 0); const auto& s = B.slot; const bool side = ch (i + ext) == 1; BandFollower::Settings f;
    f.autoRelease = Node::on (i + relAuto); f.attackMs = v (i + att); f.releaseMs = releaseMs (param (b, rel).eff, Node::on (i + since26)); f.threshold = v (i + thr); f.range = s.range; f.hz = (float) s.s.hz; f.q = (float) s.s.q; f.maxQ = side ? 2.5f : 12.0f; f.channel = side ? (int) stereo : s.chan;
    f.listen = side && ch (i + scBand) == 0 ? BandFollower::broadband : s.s.type == eq::lowShelf ? BandFollower::lowPass : s.s.type == eq::highShelf ? BandFollower::highPass : BandFollower::bandPass; B.follow.set (f, sr);
}

// When the level in the band's own region crosses the threshold the gain moves towards Range. With a sidechain the band's channel does not matter: a mono kick triggers a Side band too
// Bands made before 2.6 only; the others use BandFollower
void ProEq::detect (Band& B, const float* l, const float* r, int n)
{
    auto& s = B.slot; if (! s.dyn) { if (B.env > 0) { B.env = 0; for (auto& x : B.det) x.reset(); } B.d = 0; B.k = 0; return; }
    const auto& c = B.dc; const float at = B.att, re = B.rel, k = c.k; float env = B.env; const int t = s.s.type; auto pick = [&] (const SvfState& x) { return std::abs (t == eq::lowShelf ? x.lp : t == eq::highShelf ? x.hp : x.bp * k); };
    for (int i = 0; i < n; ++i)
    {
        float x; switch (B.ext ? (int) stereo : s.chan) { case mid: B.det[0].tick (c, 0.5f * (l[i] + r[i])); x = pick (B.det[0]); break; case side: B.det[0].tick (c, 0.5f * (l[i] - r[i])); x = pick (B.det[0]); break; case left: B.det[0].tick (c, l[i]); x = pick (B.det[0]); break; case right: B.det[0].tick (c, r[i]); x = pick (B.det[0]); break;
                                    default: B.det[0].tick (c, l[i]); B.det[1].tick (c, r[i]); x = juce::jmax (pick (B.det[0]), pick (B.det[1])); }
        env += (x - env) * (x > env ? at : re);
    }
    B.env = env + 1.0e-12f; B.lvl = toDb (env); const float over = B.lvl - B.thr, o = over <= -3 ? 0.0f : over >= 3 ? over : (over + 3) * (over + 3) / 12.0f; B.d = std::copysign (juce::jmin (std::abs (s.range), o * 0.8f), s.range); B.k = std::pow (10.0f, B.d * 0.05f) - 1;
}

void ProEq::run (Section& s, int c, float* x, int n)
{
    auto& st = s.s[c]; float s1 = st.s1, s2 = st.s2;
    if (! s.moving)
    {
        const float g = s.cur[0], a1 = 1.0f / (1.0f + g * (g + s.cur[1])), a2 = g * a1, a3 = g * a2, m0 = s.cur[2], m1 = s.cur[3], m2 = s.cur[4];
        for (int i = 0; i < n; ++i) { const float in = x[i], v3 = in - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; x[i] = m0 * in + m1 * v1 + m2 * v2; }
    }
    else
    {
        float q[5], d[5]; for (int k = 0; k < 5; ++k) { q[k] = s.cur[k]; d[k] = (s.to[k] - s.cur[k]) / (float) n; }
        for (int i = 0; i < n; ++i) { for (int k = 0; k < 5; ++k) q[k] += d[k]; const float g = q[0], a1 = 1.0f / (1.0f + g * (g + q[1])), a2 = g * a1, a3 = g * a2, in = x[i], v3 = in - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; x[i] = q[2] * in + q[3] * v1 + q[4] * v2; }
    }
    st.s1 = s1; st.s2 = s2;
}

// When type, slope, channel or on/off changes, the band fades to the clean sound over 8 ms and returns in its new form
void ProEq::serial (Band& B, float* l, float* r, int n, bool matched)
{
    const auto& s = B.slot; const bool same = B.live && s.on && B.made.type == s.s.type && B.made.slope == s.s.slope && B.madeChan == s.chan; float target = same ? 1.0f : 0.0f; bool snap = false;
    if (! same && B.fade <= 0) { if (! s.on) { B.live = false; return; } B.live = snap = true; for (auto& x : B.sec) x = {}; B.made = s.s; B.madeChan = s.chan; target = 1; if (cold) B.fade = 1; }
    if (snap || same)
    {
        auto& w = B.glide; if (snap) w = s.s; else if (! (w == s.s))
        {
            const double c = 1 - std::exp (-n / (0.012 * sr)); auto lin = [c] (double& a, double t, double eps) { a += (t - a) * c; if (std::abs (t - a) < eps) a = t; }; auto geo = [c] (double& a, double t) { a *= std::pow (t / a, c); if (std::abs (t / a - 1) < 1.0e-4) a = t; }; geo (w.hz, s.s.hz); geo (w.q, s.s.q); lin (w.gain, s.s.gain, 1.0e-3);
        }
        auto want = w; want.gain = juce::jlimit (-30.0, 30.0, want.gain + B.d); if (snap || B.madeMatched != matched || ! (want == B.made))
        {
            B.made = want; B.madeMatched = matched; B.secs = eq::sections (want); eq::Section c[eq::maxSections]; eq::design (want, sr, matched, c);
            for (int i = 0; i < B.secs; ++i) { auto& q = B.sec[i]; const double t[5] { c[i].g, c[i].k, c[i].m0, c[i].m1, c[i].m2 }; for (int k = 0; k < 5; ++k) { q.to[k] = (float) t[k]; if (snap) q.cur[k] = q.to[k]; } q.moving = ! snap; }
        }
    }
    float x[2][kChunk]; const int ch = B.madeChan, chans = ch == stereo ? 2 : 1;
    switch (ch) { case stereo: std::copy (l, l + n, x[0]); std::copy (r, r + n, x[1]); break; case left: std::copy (l, l + n, x[0]); break; case right: std::copy (r, r + n, x[0]); break; default: { const float g = ch == mid ? 0.5f : -0.5f; for (int i = 0; i < n; ++i) x[0][i] = 0.5f * l[i] + g * r[i]; } }
    float in[2][kChunk]; for (int c = 0; c < chans; ++c) std::copy (x[c], x[c] + n, in[c]);
    for (int i = 0; i < B.secs; ++i) { auto& q = B.sec[i]; for (int c = 0; c < chans; ++c) run (q, c, x[c], n); if (q.moving) { std::copy (q.to, q.to + 5, q.cur); q.moving = false; } }

    if (ch == stereo && B.fade >= 1 && target >= 1) { std::copy (x[0], x[0] + n, l); std::copy (x[1], x[1] + n, r); return; }
    const float step = target > 0.5f ? fadeStep : -fadeStep;
    for (int i = 0; i < n; ++i)
    {
        B.fade = juce::jlimit (0.0f, 1.0f, B.fade + step); const float w = fade (B.fade), d = (x[0][i] - in[0][i]) * w;
        switch (ch) { case stereo: l[i] += d; r[i] += (x[1][i] - in[1][i]) * w; break; case left: l[i] += d; break; case right: r[i] += d; break; case mid: l[i] += d; r[i] += d; break; default: l[i] += d; r[i] -= d; }
    }
}

void ProEq::linearPath (float* l, float* r, int n)
{
    auto& L = *lin; bool moved = ! juce::exactlyEqual (v (out), outWas); outWas = v (out); for (int b = 0; b < maxBands; ++b) moved = L.aim (b, bands[b].slot) || moved; L.fir.work (L, n); int act[maxBands], m = 0; for (int b = 0; b < maxBands; ++b) { if (L.fir.active (2 + b)) act[m++] = b; else bands[b].kNow = bands[b].k; }
    float k[maxBands], dk[maxBands]; for (int j = 0; j < m; ++j) { auto& B = bands[act[j]]; k[j] = B.kNow; dk[j] = (B.k - B.kNow) / (float) n; B.kNow = B.k; moved = moved || std::abs (dk[j]) > 1.0e-7f; }
    busy = moved && ! cold ? (int) sr : juce::jmax (0, busy - n);
    for (int i = 0; i < n; ++i)
    {
        int at; const bool full = L.fir.push (l[i], r[i], at); const auto y = L.main[(size_t) at]; float a = y.real(), b = y.imag();
        for (int j = 0; j < m; ++j)
        {
            k[j] += dk[j]; const auto w = L.move[act[j]][(size_t) at]; const float u = w.real() * k[j], z = w.imag() * k[j];
            switch (bands[act[j]].slot.chan) { case stereo: a += u; b += z; break; case left: a += u; break; case right: b += z; break; case mid: { const float x = 0.5f * (u + z); a += x; b += x; break; } default: { const float x = 0.5f * (u - z); a += x; b -= x; } }
        }
        l[i] = a; r[i] = b;
        if (full) { L.fir.transform(); L.fir.render (0, 1, L.main.data()); for (int c = 0; c < maxBands; ++c) if (L.fir.active (2 + c)) L.fir.render (2 + c, -1, L.move[c].data()); else std::fill (L.move[c].begin(), L.move[c].end(), FirBank::C()); L.fir.finish(); }
    }
}

// Solo: the region the band touches is heard alone
void ProEq::soloPath (float* l, float* r, int n)
{
    int want = solo.load (std::memory_order_relaxed); if (want >= maxBands || (want >= 0 && ! bands[want].slot.on)) want = -1; if (want < 0 && soloBand < 0) return;
    if (want != soloBand && soloFade <= 0) { soloBand = want; sc.reset(); for (auto& x : ss) x.reset(); if (want < 0) return; }
    const auto& s = bands[soloBand].slot; const int t = s.s.type, c = s.chan; const float step = want == soloBand ? fadeStep : -fadeStep; const bool low = t == eq::lowShelf || t == eq::lowCut, high = t == eq::highShelf || t == eq::highCut; sc.to ((float) s.s.hz, low || high ? 0.70710678f : juce::jlimit (0.5f, 12.0f, (float) s.s.q), sr, n);      // the coefficients do not step while a node is dragged or Freq is modulated
    for (int i = 0; i < n; ++i)
    {
        float a = l[i], b = r[i]; switch (c) { case mid: a = b = 0.5f * (a + b); break; case side: a = b = 0.5f * (a - b); break; case left: b = 0; break; case right: a = 0; break; default: break; }
        sc.next(); ss[0].tick (sc, a); ss[1].tick (sc, b); auto pick = [&] (const SvfState& x) { return low ? x.lp : high ? x.hp : x.bp * sc.k; }; soloFade = juce::jlimit (0.0f, 1.0f, soloFade + step); const float w = fade (soloFade); l[i] += (pick (ss[0]) - l[i]) * w; r[i] += (pick (ss[1]) - r[i]) * w;
    }
}

void ProEq::process (float* l, float* r, int n, const ChunkInfo& ci)
{
    float dl[kChunk], dr[kChunk]; std::copy (l, l + n, dl); std::copy (r, r + n, dr); if (lin != nullptr) lin->dry.process (dl, dr, n);
    // The sidechain is aligned with the clean sound the detector looks at: delayed with it in Linear Phase, no delay in the other modes. Counts as silence when not connected
    static const float silence[kChunk] {}; float el[kChunk], er[kChunk]; const float *xl = ci.sideL, *xr = ci.sideR; if (xl == nullptr) xl = xr = silence; else if (lin != nullptr) { std::copy (xl, xl + n, el); std::copy (xr, xr + n, er); lin->side.process (el, er, n); xl = el; xr = er; }
    for (int b = 0; b < maxBands; ++b) { auto& B = bands[b]; read (B, b); const bool follows = B.fresh && B.slot.on && B.slot.dyn; if (! follows && ! B.follow.resting()) B.follow.reset();
        if (follows) { B.d = B.follow.process (B.ext ? xl : dl, B.ext ? xr : dr, n); B.k = std::pow (10.0f, B.d * 0.05f) - 1; B.lvl = B.follow.level; dynUi[b].store (B.d, std::memory_order_relaxed); levelUi[b].store (B.lvl, std::memory_order_relaxed); continue; }
        if (! B.slot.on) { if (B.slot.dyn || B.env > 0) { B.slot.dyn = false; detect (B, dl, dr, n); dynUi[b] = 0; } continue; } if (B.ext) detect (B, xl, xr, n); else detect (B, dl, dr, n); dynUi[b].store (B.d, std::memory_order_relaxed); levelUi[b].store (B.slot.dyn ? B.lvl : -100.0f, std::memory_order_relaxed); }
    if (lin != nullptr) linearPath (l, r, n); else { const bool matched = ch (phase) != zeroLatency; for (auto& B : bands) if (B.live || B.slot.on) serial (B, l, r, n, matched); } cold = false;
    const float a = ag.update (dl, dr, l, r, n, Node::on (autoGain)); soloPath (l, r, n);
    if (const float t = db (v (out)) * a; gainOut.first || t != 1.0f || gainOut.cur != 1.0f) { gainOut.to (t, n); if (gainOut.step != 0 || gainOut.cur != 1.0f) for (int i = 0; i < n; ++i) { const float g = gainOut.next(); l[i] *= g; r[i] *= g; } gainOut.set (t); }

    if (feed.load (std::memory_order_relaxed) <= 0) return; feed.fetch_sub (n, std::memory_order_relaxed); auto h = tapHead.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i, ++h) { const auto k = (size_t) (h & (tapSize - 1)); tapPre[k].store (0.5f * (dl[i] + dr[i]), std::memory_order_relaxed); tapPost[k].store (0.5f * (l[i] + r[i]), std::memory_order_relaxed); tapSide[k].store (0.5f * (xl[i] + xr[i]), std::memory_order_relaxed); } tapHead.store (h, std::memory_order_release);
}

Module* makeProEq() { return new ProEq(); }
