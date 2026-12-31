// 2.6: Pro EQ dynamics (Auto Release, sidechain Full / Band), Multiband OTT without crackle, Live mode
#include "ProEq.h"
#include "Bench.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }

// Sound and sidechain are different signals here; after every block `each` may look at the module
Sig feed (RafProcessor& p, const Sig& in, const Sig* side, int block, const std::function<void (int)>& each = {})
{
    Host h; p.setPlayHead (&h); Sig y (in.size()); MidiBuffer m;
    for (int o = 0; o < in.size(); o += block)
    {
        const int n = jmin (block, in.size() - o); AudioBuffer<float> b (4, n); b.clear(); const auto at = (size_t) o;
        b.copyFrom (0, 0, in.l.data() + at, n); b.copyFrom (1, 0, in.r.data() + at, n); if (side != nullptr) { b.copyFrom (2, 0, side->l.data() + at, n); b.copyFrom (3, 0, side->r.data() + at, n); }
        countAllocs = true; p.processBlock (b, m); countAllocs = false; h.advance (n); std::copy_n (b.getReadPointer (0), n, y.l.data() + at); std::copy_n (b.getReadPointer (1), n, y.r.data() + at); if (each) each (o + n);
    }
    p.setPlayHead (nullptr); return y;
}

// A bell at 60 Hz, Q 8, that pulls down to -12 dB while the sidechain is loud
struct Duck
{
    One o { "proeq" }; ProEq& q;
    enum Detector { autoRelease, manual, before26 };
    Duck (Detector d, bool full, float thr = -24, float relMs = 1) : q (dynamic_cast<ProEq&> (*o.m))
    {
        o.set ("b1_on", 1); o.set ("b1_freq", 60); o.set ("b1_q", 8); o.set ("b1_dyn", 1); o.set ("b1_ext", 1); o.set ("b1_thr", thr); o.set ("b1_range", -12);
        o.set ("b1_scm", full ? 0.0f : 1.0f); o.set ("b1_ra", d == autoRelease ? 1.0f : 0.0f); if (d == before26) o.set ("b1_det", 0); if (d == manual) o.set ("b1_att", 0.1f);
        if (d == manual) o.m->find ("b1_rel")->setBase (ProEq::releaseNorm (relMs, true)); if (d == before26) o.m->find ("b1_rel")->setBase (ProEq::releaseNorm (jmax (5.0f, relMs), false)); o.sync();
    }
};
Sig bass (int n) { Sig s (n); for (int i = 0; i < n; ++i) { const double t = i / 48000.0; s.l[(size_t) i] = s.r[(size_t) i] = 0.3f * (float) (std::sin (tau * 60 * t) + 0.3 * std::sin (tau * 120 * t)); } return s; }

// Cut burst: a 60 Hz tone that stops within 2 ms. Drum: a kick with a natural tail; its end is where it falls below the threshold
Sig kicks (int n, bool drum, int& start, int& end, float thr)
{
    Sig s (n); start = 24000; end = start + 5760; int last = start;
    for (int i = start; i < n; ++i)
    {
        const double t = (i - start) / 48000.0; float x;
        if (drum) { const double env = std::exp (-t * 16); x = 0.9f * (float) (env * std::sin (tau * (50 * t + 5 * (1 - std::exp (-t * 40))))); if (0.9 * env > std::pow (10.0, (thr - 3) / 20)) last = i; }
        else x = i > end ? 0.0f : 0.9f * jmin (1.0f, (float) (end - i) / 96.0f) * (float) std::sin (tau * 60 * t);
        s.l[(size_t) i] = s.r[(size_t) i] = x;
    }
    if (drum) end = last; return s;
}
}

void eqDuck()
{
    allocs = 0;
    for (int drum = 0; drum < 2; ++drum)
    {
        int start = 0, end = 0; const auto side = kicks (96000, drum != 0, start, end, -24), in = bass (96000);
        for (int d = 0; d < 3; ++d) for (int full = 1; full >= 0; --full)
        {
            if (d == Duck::before26 && full) continue; Duck k ((Duck::Detector) d, full != 0); float deepest = 0; int hit = -1, back = -1; const float half = -6;
            feed (*k.o.p, in, &side, 48, [&] (int at) { const float g = k.q.dynUi[0]; deepest = jmin (deepest, g); if (g < half && hit < 0) hit = at; if (at > end) { if (g < -1) back = -1; else if (back < 0) back = at; } });
            const float ms = back < 0 ? 999.0f : (back - end) / 48.0f; say (String (drum ? "kick drum  " : "cut burst  ") + String (d == 0 ? "Auto Release" : d == 1 ? "manual 0.1/1 ms" : "before 2.6, 5 ms").paddedRight (' ', 18) + (full ? "Full" : "Band") + ": down to " + String (deepest, 1) + " dB, half way after " + String ((hit - start) / 48.0f, 1) + " ms, back below 1 dB " + String (ms, 1) + " ms after the end");
            if (d != Duck::before26) { check (ms <= 30, "back within 30 ms: " + String (ms, 1)); check (deepest < -9, "it really ducks " + String (deepest, 1)); check (hit > 0 && hit - start < 48 * 25, "attack"); } else check (drum || ms > 60, "the old detector rings " + String (ms, 1));
        }
    }
    // Kicks at 150 BPM: the bass is untouched again before the next one, and the sound itself follows (not only the number on screen)
    {
        const auto in = bass (48000 * 3); Sig side (in.size()); for (int i = 0; i < side.size(); ++i) { const double t = (i % 19200) / 48000.0; side.l[(size_t) i] = side.r[(size_t) i] = t < 0.09 ? 0.9f * (float) std::sin (tau * 55 * t) : 0.0f; }
        for (int full = 0; full < 2; ++full) { Duck k (Duck::autoRelease, full != 0); const auto y = feed (*k.o.p, in, &side, 256); const int c = 19200 * 5; const float during = dB (rms (y, c + 1600, c + 4000) / rms (in, c + 1600, c + 4000)), after = dB (rms (y, c + 9600, c + 17600) / rms (in, c + 9600, c + 17600)); say (String (full ? "Full" : "Band") + ", 150 BPM: bass during the kick " + String (during, 1) + " dB, 110 ms after it " + String (after, 2) + " dB"); check (during < -4 && after > -0.6f, "ducks and returns"); }
    }
    // Auto Release: a long note lets go slower than a hit
    {
        const auto in = bass (48000 * 5); Sig side (in.size()); const int end = 48000 * 3; for (int i = 24000; i < end; ++i) side.l[(size_t) i] = side.r[(size_t) i] = 0.9f * (float) std::sin (tau * 50 * i / 48000.0);
        for (int full = 0; full < 2; ++full) { Duck k (Duck::autoRelease, full != 0); int half = -1, back = -1; float lo = 0, hi = -100; feed (*k.o.p, in, &side, 48, [&] (int at) { const float g = k.q.dynUi[0]; if (at > end - 24000 && at < end) { lo = jmin (lo, g); hi = jmax (hi, g); } if (at > end && half < 0 && g > -6) half = at; if (at > end && back < 0 && g > -1) back = at; });
            say (String (full ? "Full" : "Band") + ", 2.5 s tone: ripple " + String (hi - lo, 2) + " dB, half released after " + String ((half - end) / 48.0f, 0) + " ms, below 1 dB after " + String ((back - end) / 48.0f, 0) + " ms"); check (hi - lo < 0.5f, "steady gain " + String (hi - lo, 2)); check (back - end > 48 * 120 && back - end < 48 * 400, "slow stage"); }
    }
    // The manual knob means what it shows: 90 % of the way within the time (plus the hold it reads the level with)
    for (float rel : { 5.0f, 20.0f, 100.0f, 500.0f })
    {
        const auto in = bass (96000 * 2); int start = 0, end = 0; const auto side = kicks (96000 * 2, false, start, end, -24); Duck k (Duck::manual, true, -40, rel); int back = -1; feed (*k.o.p, in, &side, 48, [&] (int at) { if (at > end && back < 0 && k.q.dynUi[0] > -1.2f) back = at; });
        const float ms = (back - end) / 48.0f; say ("Release " + String (rel, 0) + " ms: 90 % released after " + String (ms, 1) + " ms"); check (ms > rel * 0.5f && ms < rel * 1.35f + 6, "calibrated release " + String (ms, 1));
    }
    // Band listens near its frequency only, Full to everything
    { const auto in = bass (48000), side = sine (3000, 48000, 0.7f); for (int full = 0; full < 2; ++full) { Duck k (Duck::autoRelease, full != 0); feed (*k.o.p, in, &side, 256); const float g = k.q.dynUi[0]; say (String (full ? "Full" : "Band") + " with a 3 kHz sidechain: " + String (g, 1) + " dB"); check (full ? g < -11 : g > -0.5f, "listening range"); } }
    // Internal trigger: still a dynamic band for its own region
    for (float hz : { 60.0f, 500.0f, 4000.0f }) { One o ("proeq"); auto& q = dynamic_cast<ProEq&> (*o.m); o.set ("b1_on", 1); o.set ("b1_freq", hz); o.set ("b1_q", 6); o.set ("b1_dyn", 1); o.set ("b1_thr", -30); o.set ("b1_range", -9); o.sync(); o.go (sine (hz, 48000, 0.5f)); const float a = q.dynUi[0]; o.go (sine (hz * 4, 48000, 0.5f)); const float b = q.dynUi[0]; say ("internal, " + String (hz, 0) + " Hz: own tone " + String (a, 1) + " dB, two octaves above " + String (b, 1) + " dB"); check (a < -8.5f && b > (hz < 100 ? -9.1f : -1.0f), "selective"); }

    // Version gate
    {
        One o ("proeq"); auto t = o.p->rack.toTree (false); check ((int) t["version"] == kStateVersion && kStateVersion == 8, "state version 8"); check (o.m->find ("b12_ra")->base > 0.5f && o.m->find ("b12_det")->base > 0.5f && o.m->find ("b1_scm")->base < 0.5f, "new bands: Auto Release, Full");
        auto old = t.createCopy(); old.setProperty ("version", 6, nullptr); for (auto lane : old) if (lane.hasType ("LANE")) for (auto x : lane) { for (int b = 1; b <= 12; ++b) for (auto* id : { "ra", "scm", "det", "byp" }) x.removeProperty ("p_b" + String (b) + "_" + id, nullptr); x.setProperty ("p_b2_rel", ProEq::releaseNorm (80, false), nullptr); }
        auto p = make(); p->rack.fromTree (old); auto& q = dynamic_cast<ProEq&> (*p->rack.lane (0).modules[0]); auto &rel = q.param (1, ProEq::rel); check (q.base (1, ProEq::relAuto) < 0.5f && q.base (1, ProEq::scBand) > 0.5f && q.base (1, ProEq::since26) < 0.5f, "a 2.5 project keeps its detector"); check (rel.def.text (rel.base).getFloatValue() == 80, "and shows the same time: " + rel.def.text (rel.base));
        q.modernise (1); check (rel.def.text (rel.base).getFloatValue() == 80 && q.base (1, ProEq::since26) > 0.5f, "updating a band keeps its time: " + rel.def.text (rel.base)); const auto n = rel.def.read ("1 ms"); check (n.has_value() && *n < 0.001f && rel.def.text (*n).getFloatValue() == 1, "1 ms can be typed"); check (std::abs (rel.defaultNorm() - ProEq::releaseNorm (120, true)) < 1.0e-5f, "default 120 ms");
    }
    // Load of twelve dynamic bands, old and new detector
    { double ms[2]; for (int k = 0; k < 2; ++k) { One o ("proeq"); for (int b = 1; b <= 12; ++b) { const String id = "b" + String (b) + "_"; o.set (id + "on", 1); o.set (id + "dyn", 1); o.set (id + "freq", 40.0f * std::pow (1.7f, (float) b)); o.set (id + "thr", -40); o.set (id + "det", (float) k); } o.sync(); const auto in = testSignal (96000); double best = 1.0e9; for (int i = 0; i < 5; ++i) { double t = 0; run (*o.p, in, { 512 }, false, &t); best = jmin (best, t); } ms[k] = best * 50; } say ("12 dynamic bands: before 2.6 " + String (ms[0], 2) + " %, now " + String (ms[1], 2) + " %"); timing (ms[1] < ms[0] + 1, "load"); }
    check (allocs == 0, "no allocation on the audio thread");
}

//==============================================================================
namespace
{
// Energy above 9 kHz: clicks spread there, a driven low sound hardly reaches it
Sig highs (const Sig& s) { Sig y (s.size()); for (int c = 0; c < 2; ++c) { auto& a = c ? s.r : s.l; auto& b = c ? y.r : y.l; std::vector<float> x (a), z (a.size()); for (int pass = 0; pass < 4; ++pass) { const double w = std::tan (MathConstants<double>::pi * 9000 / 48000), k = 1.4142, n = 1 / (1 + k * w + w * w); double x1 = 0, x2 = 0, y1 = 0, y2 = 0; for (size_t i = 0; i < x.size(); ++i) { const double v = n * (x[i] - 2 * x1 + x2) - 2 * n * (w * w - 1) * y1 - n * (1 - k * w + w * w) * y2; x2 = x1; x1 = x[i]; y2 = y1; y1 = v; z[i] = (float) v; } x = z; } b = x; } return y; }
float step (const Sig& s, int from) { float m = 0; for (int i = jmax (1, from); i < s.size(); ++i) m = jmax (m, std::abs (s.l[(size_t) i] - s.l[(size_t) i - 1])); return m; }

enum Source { lowSine, chord, drums, gaps, numSources };
const char* sourceName (int k) { const char* n[] { "80 Hz sine", "saw chord", "drums", "notes and silence" }; return n[k]; }
Sig source (int k)
{
    Sig s (48000 * 4); Random rnd (5); double ph[4] {};
    for (int i = 0; i < s.size(); ++i)
    {
        const double t = i / 48000.0; double x = 0;
        if (k == lowSine) x = 0.5 * std::sin (tau * 80 * t);
        else if (k == chord) { const double hz[] { 110, 138.59, 164.81, 220 }; for (int c = 0; c < 4; ++c) { ph[c] += hz[c] / 48000; ph[c] -= std::floor (ph[c]); x += 0.12 * (2 * ph[c] - 1); } }
        else if (k == drums) { const double u = std::fmod (t, 0.5), v = std::fmod (t + 0.25, 0.5); x = 0.8 * std::exp (-u * 14) * std::sin (tau * (50 * u + 5 * (1 - std::exp (-u * 40)))) + 0.4 * std::exp (-v * 22) * (rnd.nextFloat() * 2 - 1); }
        else { const double u = std::fmod (t, 0.4); if (u < 0.2) x = 0.4 * jmin (1.0, (0.2 - u) * 500) * std::sin (tau * 220 * u); }
        s.l[(size_t) i] = s.r[(size_t) i] = (float) x;
    }
    return s;
}

// Click energy: what is left of the output after the smoothest gain (least squares over 2 ms) that explains it is taken out, above 9 kHz
Sig clicks (const Sig& x, const Sig& y)
{
    Sig e (x.size()); const int w = 48; double xy = 0, xx = 1.0e-12; const int n = x.size();
    for (int i = -w; i < n; ++i) { if (const int a = i + w; a < n) { xy += (double) x.l[(size_t) a] * y.l[(size_t) a]; xx += (double) x.l[(size_t) a] * x.l[(size_t) a]; } if (const int b = i - w - 1; b >= 0) { xy -= (double) x.l[(size_t) b] * y.l[(size_t) b]; xx -= (double) x.l[(size_t) b] * x.l[(size_t) b]; } if (i >= 0) e.l[(size_t) i] = e.r[(size_t) i] = y.l[(size_t) i] - (float) (xy / jmax (1.0e-9, xx)) * x.l[(size_t) i]; }
    return highs (e);
}
// One band only (crossovers at their ends), so that a single gain explains everything the OTT does
// The crackle lived where the driven sound leaves a band near the point at which Upward starts: the old follower cut its gain from single samples there
void oneBand()
{
    float worst[2] { -200, -200 };
    for (int k = 1; k < numSources + 1; ++k) for (float time : { 1.0f, 0.25f }) for (float out : { -12.0f, -30.0f, -36.0f })
    {
        Sig in = k < numSources ? source (k) : Sig (48000 * 4); if (k == numSources) { Random rnd (9); for (int i = 0; i < in.size(); ++i) in.l[(size_t) i] = in.r[(size_t) i] = 0.3f * (rnd.nextFloat() * 2 - 1); }
        auto chain = [&] (int engine, float depth) { auto p = make(); auto d = p->rack.addInternal (0, -1, "dist"); d->find ("drive")->setValue (48); d->find ("out")->setValue (jmax (-24.0f, out)); if (out < -24) p->rack.addInternal (0, -1, "gain")->find ("gain")->setValue (out + 24); for (int i = 0; i < 2; ++i) { auto lp = p->rack.addInternal (0, -1, "filter"); lp->find ("cut")->setValue (2500); auto hp = p->rack.addInternal (0, -1, "filter"); hp->find ("type")->setValue (1); hp->find ("cut")->setValue (150); }
            auto m = p->rack.addInternal (0, -1, "multi"); m->find ("f1")->setValue (40); m->find ("f2")->setValue (10000); m->find ("depth")->setValue (depth); m->find ("up")->setValue (1); m->find ("time")->setValue (time); m->find ("safe")->setBase ((float) engine); p->rack.changed(); return run (*p, in, { 512 }); };
        const auto x = chain (0, 0), a = chain (0, 1), b = chain (1, 1); const auto ca = clicks (x, a), cb = clicks (x, b); const int f = 9600, n = x.size();
        say (String (k < numSources ? sourceName (k) : "noise").paddedRight (' ', 18) + "out " + String (out, 0) + ", time " + String (time, 2) + ", peak in " + String (dB (peak (x, f)), 1) + ":  click rms " + String (dB (rms (ca, f, n) / rms (a, f, n)), 1) + " > " + String (dB (rms (cb, f, n) / rms (b, f, n)), 1) + "   click peak " + String (dB (peak (ca, f) / peak (a, f)), 1) + " > " + String (dB (peak (cb, f) / peak (b, f)), 1) + "   level " + String (dB (rms (a, f, n)), 1) + " > " + String (dB (rms (b, f, n)), 1) + "   peak " + String (dB (peak (a, f)), 1) + " > " + String (dB (peak (b, f)), 1));
        const float pa = dB (peak (ca, f) / peak (a, f)), pb = dB (peak (cb, f) / peak (b, f)); worst[0] = jmax (worst[0], pa); if (k != gaps) worst[1] = jmax (worst[1], pb); check (pb < pa + 6 || pb < -80, "no new clicks " + String (pb, 1)); check (std::abs (dB (rms (b, f, n) / rms (a, f, n))) < 3.2f, "same loudness");
    }
    say ("one band, clicks above 9 kHz against the peak: before 2.6 up to " + String (worst[0], 1) + " dB, now " + String (worst[1], 1) + " dB"); check (worst[0] > -45, "the old follower crackles " + String (worst[0], 1)); check (worst[1] < -80, "the new one does not " + String (worst[1], 1));
}
}

void ottSmooth()
{
    allocs = 0; oneBand(); float worst[2] {};
    for (int k = 0; k < numSources; ++k) for (float drive : { 24.0f, 48.0f })
    {
        const auto in = source (k); auto chain = [&] (int engine) { auto p = make(); auto d = p->rack.addInternal (0, -1, "dist"); d->find ("type")->setValue (0); d->find ("drive")->setValue (drive); if (engine >= 0) { auto m = p->rack.addInternal (0, -1, "multi"); m->find ("depth")->setValue (1); m->find ("up")->setValue (1); m->find ("safe")->setBase ((float) engine); } p->rack.changed(); return run (*p, in, { 512 }); };
        const auto dry = chain (-1), old = chain (0), now = chain (1); const int from = 9600; auto rel = [&] (const Sig& y) { return dB (rms (highs (y), from, y.size()) / rms (y, from, y.size())); }; auto hop = [&] (const Sig& y) { return step (y, from) / jmax (1.0e-6f, peak (y, from)); };
        const float h0 = rel (dry), h1 = rel (old), h2 = rel (now); worst[0] = jmax (worst[0], h1 - h0); worst[1] = jmax (worst[1], h2 - h0);
        say (String (sourceName (k)).paddedRight (' ', 18) + "Tube +" + String (drive, 0) + " dB > OTT: above 9 kHz against the level " + String (h0, 1) + " dB driven only, " + String (h1, 1) + " before 2.6, " + String (h2, 1) + " now;  sample step/peak " + String (hop (dry), 3) + " / " + String (hop (old), 3) + " / " + String (hop (now), 3) + ";  peak " + String (dB (peak (dry)), 1) + " / " + String (dB (peak (old)), 1) + " / " + String (dB (peak (now)), 1) + " dBFS");
        check (finite (now) && peak (now) < 3.2f, "finite, peak " + String (dB (peak (now)), 1)); check (hop (now) < hop (dry) * 1.5f + 0.02f, "no steps that the driven sound does not have"); check (peak (now) < jmax (1.26f, peak (old) * 1.12f), "not hotter than before");
    }
    say ("most high-frequency energy added by OTT: before 2.6 " + String (worst[0], 1) + " dB, now " + String (worst[1], 1) + " dB");
    // A pure tone: what the gain adds shows as anything that is not a harmonic
    for (double hz : { 80.0, 220.0, 1000.0 }) { float noise[2]; for (int e = 0; e < 2; ++e) { auto p = make(); auto d = p->rack.addInternal (0, -1, "dist"); d->find ("drive")->setValue (48); auto m = p->rack.addInternal (0, -1, "multi"); m->find ("depth")->setValue (1); m->find ("up")->setValue (1); m->find ("safe")->setBase ((float) e); p->rack.changed(); const auto y = run (*p, sine (hz, 144000), { 512 }); noise[e] = kink (y, 72000, y.size()); } say (String (hz, 0) + " Hz driven +48 dB: sharpest bend before 2.6 " + String (noise[0], 4) + ", now " + String (noise[1], 4)); check (noise[1] <= noise[0] * 1.15f, "no sharper than before"); }
    // The switch itself
    { One o ("multi"); auto* m = o.m->find ("safe"); check (m != nullptr && m->base > 0.5f && m->def.hidden && m->def.noMod, "new modules are smooth"); auto t = o.p->rack.toTree (false); t.setProperty ("version", 6, nullptr); for (auto lane : t) if (lane.hasType ("LANE")) for (auto x : lane) x.removeProperty ("p_safe", nullptr); auto q = make(); q->rack.fromTree (t); auto n = q->rack.lane (0).modules[0]; check (n->find ("safe")->base < 0.5f && n->find ("linenv")->base > 0.5f, "a 2.5 project keeps its follower"); }
    for (const float to : { 1.0f, 0.0f }) { One o ("multi"); o.set ("safe", 1 - to); o.set ("depth", 1); o.sync(); const auto y = feed (*o.p, sine (110, 72000, 0.1f), nullptr, 256, [&] (int at) { if (at == 48128) o.m->find ("safe")->setBase (to); }); const float before = kink (y, 40000, 48000), during = kink (y, 48000, 56000); say (String (to > 0 ? "old to new" : "new to old") + " while playing: sharpest bend " + String (during, 5) + " (before " + String (before, 5) + ")"); check (during < before * 1.6f + 0.0005f, "no click when switching"); }
    { double ms[2]; const auto in = testSignal (96000); for (int k = 0; k < 2; ++k) { One o ("multi"); o.set ("safe", (float) k); o.sync(); double best = 1.0e9; for (int i = 0; i < 5; ++i) { double t = 0; run (*o.p, in, { 512 }, false, &t); best = jmin (best, t); } ms[k] = best * 50; } say ("OTT load: before 2.6 " + String (ms[0], 2) + " %, now " + String (ms[1], 2) + " %"); timing (ms[1] < ms[0] + 0.8, "load"); }
    check (allocs == 0, "no allocation on the audio thread");
}

//==============================================================================
void liveMode()
{
    auto heavy = [] (Rack& r, bool bands)
    {
        if (bands) { r.setBands (3); r.setLinearSplit (true); }
        r.addInternal (0, -1, "pitch")->find ("semi")->setValue (-5); auto q = r.addInternal (1, -1, "proeq"); q->find ("phase")->setValue (2); q->find ("b1_on")->setBase (1); q->find ("b1_gain")->setValue (6); auto s = r.addInternal (2, -1, "spect"); s->find ("tilt")->setValue (0.5f); s->find ("mix")->setValue (1); r.addInternal (2, -1, "filter")->find ("cut")->setValue (4000);
        r.master->params[2]->setBase (1); r.commit(); r.changed();
    };
    const auto in = testSignal (96000);
    for (int bands = 0; bands < 2; ++bands)
    {
        auto p = make(); auto& r = p->rack; heavy (r, bands != 0); const int full = p->getLatencySamples(); const auto want = run (*p, in, { 512 }); const auto tree = r.toTree (false); r.resetHistory();
        r.setLive (true); const int fast = p->getLatencySamples(); say (String (bands ? "Multiband" : "Lanes") + ": latency " + String (full / 48.0, 1) + " ms, Live " + String (fast / 48.0, 2) + " ms"); check (full > 48 * 20 && fast <= 72, "Live latency " + String (fast)); check (r.toTree (false).isEquivalentTo (tree) && ! r.canUndo(), "the patch is not touched, no undo step");
        int marked = 0; for (int l = 0; l < kNumLanes; ++l) for (auto* m : r.lane (l).modules) marked += m->liveNow() ? 1 : 0; check (marked == 3, "three cards marked: " + String (marked));
        p->prepareToPlay (48000, 512); allocs = 0; const auto quick = run (*p, in, { 512 }); check (finite (quick) && peak (quick) > 0.05f && allocs == 0, "Live plays, no allocation"); check (peak (quick) < 4, "level");
        r.setLive (false); check (p->getLatencySamples() == full, "latency back"); p->prepareToPlay (48000, 512); check (diff (run (*p, in, { 512 }), want) == 0, "switched off: bit for bit the old sound");
        // Render: the host prepares again in offline mode
        r.setLive (true); p->setNonRealtime (true); p->prepareToPlay (48000, 512); check (p->getLatencySamples() == full && ! r.playsLive(), "a render has the full latency"); auto q = make(); heavy (q->rack, bands != 0); q->setNonRealtime (true); q->prepareToPlay (48000, 512); const auto render = run (*q, in, { 512 }); check (diff (run (*p, in, { 512 }), render) == 0, "a render with Live on is bit for bit the one without");
        p->setNonRealtime (false); pump (300); check (r.playsLive() && p->getLatencySamples() == fast, "after the render Live is back");
        // A host that only flips the flag between two blocks
        run (*p, in, { 512 }); p->setNonRealtime (true); const auto late = run (*p, in, { 512 }); pump (150); /* the message thread tells the host */ check (p->getLatencySamples() == full && finite (late) && ! r.playsLive(), "flag flipped while running: full engines from the first block"); const float d = dB (rms (late, 48000, 96000) / rms (render, 48000, 96000)); check (std::abs (d) < 0.5f, "same level as a render " + String (d, 2)); p->setNonRealtime (false); pump (300);
        // Saved with the project, not with a patch
        MemoryBlock mb; p->getStateInformation (mb); auto z = make(); z->setStateInformation (mb.getData(), (int) mb.getSize()); check (z->rack.isLive() && z->getLatencySamples() == fast, "the project remembers Live"); check (! r.toTree (false).hasProperty ("live"), "a patch does not");
    }
    {   // Switching while a tone plays: a fade, no click
        auto p = make(); auto& r = p->rack; auto q = r.addInternal (0, -1, "proeq"); q->find ("phase")->setValue (2); r.addInternal (0, -1, "spect"); r.changed(); const auto y = feed (*p, sine (110, 48000 * 4, 0.4f), nullptr, 256, [&] (int at) { if (at == 256 * 250) r.setLive (true); if (at == 256 * 500) r.setLive (false); });
        const float calm = kink (y, 30000, 60000), a = kink (y, 64000, 90000), b = kink (y, 128000, 160000); say ("switching while playing: sharpest bend on " + String (a / calm, 1) + "x, off " + String (b / calm, 1) + "x of the tone"); check (a < calm * 6 && b < calm * 6, "no click");
    }
    { auto p = make(); auto s = p->rack.addInternal (0, -1, "spect"); s->find ("tilt")->setValue (1); s->find ("mix")->setValue (1); p->rack.setLive (true); p->prepareToPlay (48000, 512); const auto y = run (*p, in, { 512 }); check (diff (y, in, 4800) < 1.0e-6f && p->getLatencySamples() == 0, "Spectral FX passes the sound untouched"); }
}
