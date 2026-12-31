// 2.5: Multiband OTT without a spike at the start of playback, held Space, factory patches made for the release
#include "Presets.h"
#include "Bench.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }

// Silence (or a quiet tail) followed by a loud note
struct Onset { Sig in; int at; float top; };
Onset note (double hz, float level, float before)
{
    const int at = 24000; Onset o { Sig (at + 72000), at, level };
    for (int i = 0; i < o.in.size(); ++i) o.in.l[(size_t) i] = o.in.r[(size_t) i] = i < at ? before * (float) std::sin (tau * 330 * i / 48000) : level * (float) std::sin (tau * hz * (i - at) / 48000);
    return o;
}
Onset drum (float level, float before)
{
    auto o = note (100, level, before); Random rnd (11); float most = 0;
    for (int i = o.at; i < o.in.size(); ++i) { const double t = (i % 24000) / 48000.0; const float x = (float) (std::exp (-t * 9) * std::sin (tau * (52 * t + 9 * (1 - std::exp (-t * 30)))) + 0.35 * std::exp (-t * 120) * (rnd.nextFloat() * 2 - 1)); o.in.l[(size_t) i] = o.in.r[(size_t) i] = x; most = jmax (most, std::abs (x)); }
    for (int i = o.at; i < o.in.size(); ++i) { o.in.l[(size_t) i] *= level / most; o.in.r[(size_t) i] *= level / most; } return o;
}
float peakIn (const Sig& s, int a, int b) { float p = 0; for (int i = a; i < jmin (b, s.size()); ++i) p = jmax (p, std::abs (s.l[(size_t) i]), std::abs (s.r[(size_t) i])); return p; }
float jumpIn (const Sig& s, int a, int b) { float p = 0; for (int i = a; i < jmin (b, s.size()); ++i) p = jmax (p, std::abs (s.l[(size_t) i] - s.l[(size_t) i - 1])); return p; }
bool newest = false;      // the engine called clean: the one of 2.5 or the one of 2.6
Sig ott (const Sig& in, bool clean, float up = 1, float down = 1, float depth = 1, double sr = 48000) { One o ("multi", sr); o.set ("linenv", clean ? 1.0f : 0.0f); o.set ("safe", clean && newest ? 1.0f : 0.0f); o.set ("depth", depth); o.set ("up", up); o.set ("down", down); o.sync(); return o.go (in, 512); }
}

// Every factory patch: the engines the new ones promise, hot and broken input, all macros at their ends, a loud start out of silence
void patchSafety()
{
    struct Want { const char *patch, *type, *param; float value; }; for (auto& w : std::initializer_list<Want> { { "Poly Shimmer Choir", "pitch", "mode", 1 }, { "Poly Formant Vocal", "pitch", "mode", 2 }, { "Poly Formant Vocal", "comp", "mode", 1 }, { "Spectral Scale Pad", "spect", "lock", 1 }, { "Erosion Drum Grit", "erosion", "mode", 2 }, { "Opto Warm Vocal", "comp", "mode", 2 }, { "Dynamic Pro EQ Sculpt", "proeq", "b3_dyn", 1 }, { "Granular Cloud Texture", "grain", "mode", 0 }, { "OTT Clean Punch", "multi", "linenv", 1 }, { "Mid-Side Master Glue", "comp", "mode", 1 } })
    { auto p = make(); const int i = PatchLibrary::factoryIndex (w.patch); check (i > 0, String (w.patch) + " exists"); if (i <= 0) continue; Presets::loadFactory (p->rack, i); bool found = false; for (int l = 0; l < kNumLanes; ++l) for (auto* m : p->rack.lane (l).modules) if (m->type == w.type) if (auto* q = m->find (w.param)) found = found || std::abs (q->def.toValue (q->base) - w.value) < 0.01f; check (found, String (w.patch) + ": " + w.type + " " + w.param); }
    { auto p = make(); Presets::loadFactory (p->rack, PatchLibrary::factoryIndex ("Mid-Side Master Glue")); check (p->rack.getBands() == kMidSide, "Mid/Side split"); Presets::loadFactory (p->rack, PatchLibrary::factoryIndex ("Pitch-Tracked Resonator")); int linked = 0; for (auto* c : p->rack.getConnections()) if (c->param == "cut" && c->source >= kFirstDynamicId && c->amount > 0.99f) ++linked; check (linked == 1, "the tracker drives the cutoff one to one"); }
    // The two older patches with OTT: the clean follower takes the spike at the start and leaves the rest as it was
    for (auto* n : { "Multiband OTT Air", "Parallel Destroyer" }) { const auto busy = testSignal (144000); const auto hit = note (220, 0.25f, 0); Sig y[2], z[2]; for (int k = 0; k < 2; ++k) { auto p = make(); Presets::loadFactory (p->rack, PatchLibrary::factoryIndex (n)); for (int l = 0; l < kNumLanes; ++l) for (auto* m : p->rack.lane (l).modules) if (m->type == "multi") { m->find ("linenv")->setBase ((float) k); m->find ("safe")->setBase ((float) k); } y[k] = run (*p, busy, { 512 }); auto q = make(); q->rack.fromTree (p->rack.toTree (false)); z[k] = run (*q, hit.in, { 512 }); } const float level = dB (rms (y[1], 48000, 144000) / rms (y[0], 48000, 144000)); say (String (n).paddedRight (' ', 20) + "clean against old follower: level while playing " + String (level, 2) + " dB, first 50 ms of a note after silence " + String (dB (peakIn (z[0], hit.at, hit.at + 2500)), 1) + " -> " + String (dB (peakIn (z[1], hit.at, hit.at + 2500)), 1) + " dBFS (later " + String (dB (peakIn (z[1], hit.at + 48000, hit.in.size())), 1) + ")"); }
    const auto in = testSignal (48000); for (int i = 15; i < (int) getFactoryPresets().size(); ++i) { auto p = make(); Presets::loadFactory (p->rack, i); const float t = peak (run (*p, in, { 512 })); check (t <= 1.0f, getFactoryPresets()[(size_t) i].name + ": stays below 0 dBFS " + String (dB (t), 1)); } float worst = 0; String worstName; auto& f = getFactoryPresets(); for (int i = 1; i < (int) f.size(); ++i)
    {
        float top = 0; for (int k = 0; k < 3; ++k)
        {
            auto p = make(); Presets::loadFactory (p->rack, i); for (int m = 0; m < 4; ++m) p->rack.macros->params[m]->setBase (k == 0 ? 0.0f : k == 1 ? 1.0f : (float) ((i + m) % 2)); auto x = in; for (int n = 0; n < x.size(); ++n) { x.l[(size_t) n] *= 5; x.r[(size_t) n] *= -5; } if (k == 2) { x.l[9000] = std::numeric_limits<float>::quiet_NaN(); x.r[12000] = std::numeric_limits<float>::infinity(); x.l[15000] = 1.0e6f; }
            allocs = 0; const auto y = run (*p, x, { 512, 31 }); check (finite (y) && allocs == 0, f[(size_t) i].name + ": finite, no allocation"); top = jmax (top, peak (y));
        }
        if (top > worst) { worst = top; worstName = f[(size_t) i].name; } check (top < 7.95f, f[(size_t) i].name + ": below the fuse ceiling " + String (dB (top), 1));
        auto p = make(); Presets::loadFactory (p->rack, i); const auto o = drum (0.5f, 0); const auto y = run (*p, o.in, { 512 }); const int late = o.at + p->getLatencySamples(); const float first = peakIn (y, o.at, late + 2400), after = peakIn (y, late + 24000, y.size()); say (f[(size_t) i].name.paddedRight (' ', 28) + "first hit after silence " + String (dB (first), 1) + " dBFS, second hit " + String (dB (after), 1) + " dBFS"); check (first < 1.6f, f[(size_t) i].name + ": first hit " + String (dB (first), 1));
    }
    say ("hottest patch with +14 dB input and macros at their ends: " + worstName + " " + String (dB (worst), 1) + " dBFS");
}

void themeFolder()
{
    const auto keep = ThemeManager::flOverride; const auto base = File::getSpecialLocation (File::tempDirectory).getChildFile ("raf-test").getChildFile ("fl-" + Uuid().toString().substring (0, 8)); const auto il = base.getChildFile ("Image-Line");
    for (auto* n : { "FL Studio 21", "FL Studio 2025", "FL Studio 2026", "FL Studio 20" }) check (il.getChildFile (n).getChildFile ("Artwork/Themes").createDirectory().wasOk(), "folder"); il.getChildFile ("FL Studio 2027").createDirectory(); il.getChildFile ("FL Studio ASIO").createDirectory();
    ThemeManager::flOverride = base.getChildFile ("nowhere/__current.flstheme"); check (ThemeManager::flThemeFolder (base) == il.getChildFile ("FL Studio 2026/Artwork/Themes"), "newest installed FL Studio that has themes: " + ThemeManager::flThemeFolder (base).getFullPathName());
    ThemeManager::flOverride = il.getChildFile ("FL Studio 21/__current.flstheme"); check (ThemeManager::flThemeFolder (base) == il.getChildFile ("FL Studio 21"), "the folder of FL's current theme comes first");
    ThemeManager::flOverride = base.getChildFile ("nowhere/__current.flstheme"); check (ThemeManager::flThemeFolder (base.getChildFile ("empty")).isDirectory(), "no FL Studio: a folder that exists"); ThemeManager::flOverride = keep; base.deleteRecursively();
}

void ottOnset (bool smooth)
{
    allocs = 0; newest = smooth; say (smooth ? "--- the engine of 2.6 as clean ---" : "--- the engine of 2.5 as clean ---");
    {   // The switch: new modules start clean, projects without it stay on the old follower, and it survives saving
        One o ("multi"); auto* m = o.m->find ("linenv"); check (m != nullptr && o.m->params.size() == 13 && o.m->params[11].get() == m && m->base > 0.5f && m->def.hidden && m->def.noMod, "a new module starts clean and shows no extra knob");
        auto t = o.p->rack.toTree (false); check ((int) t["version"] == kStateVersion && kStateVersion == 7, "state version 7"); auto old = t.createCopy(); old.setProperty ("version", 5, nullptr); for (auto lane : old) if (lane.hasType ("LANE")) for (auto x : lane) x.removeProperty ("p_linenv", nullptr);
        auto q = make(); q->rack.fromTree (old); auto* k = q->rack.lane (0).modules[0]->find ("linenv"); check (k->base < 0.5f && q->rack.lane (0).modules[0]->find ("smooth")->base > 0.5f, "a 2.4 project opens with the old follower and keeps its smooth crossover");
        auto z = make(); z->rack.fromTree (q->rack.toTree (false)); check (z->rack.lane (0).modules[0]->find ("linenv")->base < 0.5f, "saving it again changes nothing"); PatchLibrary::init (z->rack); check ((int) z->rack.toTree (false)["version"] == kStateVersion && z->rack.lane (0).modules.isEmpty(), "Init");
    }
    // Upward 100 %, Downward 100 %, Depth 100 %: the first 50 ms after silence
    struct Case { String name; Onset o; }; std::vector<Case> cases; for (float level : { 0.25f, 0.5f }) { for (double hz : { 60.0, 220.0, 1000.0, 5000.0 }) cases.push_back ({ String (roundToInt (hz)) + " Hz sine", note (hz, level, 0) }); cases.push_back ({ "drum hit", drum (level, 0) }); }
    float worst[2] {}, jump[2] {}; for (auto& c : cases)
    {
        String line = c.name.paddedRight (' ', 14) + String (dB (c.o.top), 0) + " dBFS from silence:"; for (int k = 0; k < 2; ++k)
        {
            const auto y = ott (c.o.in, k == 1); const float first = peakIn (y, c.o.at, c.o.at + 2400), steady = peakIn (y, c.o.at + 48000, y.size()), over = dB (first / jmax (steady, c.o.top)), step = jumpIn (y, c.o.at, c.o.at + 2400) / jumpIn (c.o.in, c.o.at, c.o.at + 2400);
            line << (k ? "   clean " : " old ") << String (over, 1) << " dB over (steady " << String (dB (steady), 1) << "), sample step x" << String (step, 2); worst[k] = jmax (worst[k], over); jump[k] = jmax (jump[k], step); check (finite (y), "finite");
        }
        say (line);
    }
    say ("worst overshoot: old " + String (worst[0], 1) + " dB, clean " + String (worst[1], 1) + " dB; largest sample step against the input: old x" + String (jump[0], 2) + ", clean x" + String (jump[1], 2));
    check (worst[0] > 6, "the old follower really has the spike " + String (worst[0], 1)); check (worst[1] < 3, "clean onset stays within +3 dB " + String (worst[1], 1)); check (jump[1] < 1.42f, "no sample step beyond +3 dB of the input " + String (jump[1], 2));
    // A loud note out of a quiet, boosted tail: the boost is gone before the note can carry it
    for (float level : { 0.25f, 0.5f }) for (int d = 0; d < 2; ++d) { const auto o = d ? drum (level, 0.0018f) : note (220, level, 0.0018f); float over[2]; for (int k = 0; k < 2; ++k) { const auto y = ott (o.in, k == 1, 1, 0); over[k] = dB (peakIn (y, o.at, o.at + 2400) / level); } say (String (d ? "drum hit" : "220 Hz") + " " + String (dB (level), 0) + " dBFS out of a -55 dBFS tail, Downward 0: old +" + String (over[0], 1) + " dB, clean +" + String (over[1], 1) + " dB"); check (over[1] < 3, "boost given back at once " + String (over[1], 1)); }
    // Upward compression still does its job on quiet material
    for (double hz : { 60.0, 1000.0, 6000.0 }) { const auto in = sine (hz, 96000, 0.00398f); float g[2][2]; for (int k = 0; k < 2; ++k) for (int u = 0; u < 2; ++u) g[k][u] = dB (rms (ott (in, k == 1, (float) u), 72000, 96000) / rms (in, 72000, 96000)); const float lift = g[1][1] - g[1][0]; say (String (roundToInt (hz)) + " Hz at -48 dBFS: Upward adds " + String (lift, 1) + " dB (old " + String (g[0][1] - g[0][0], 1) + "), total gain with Downward 100 %: " + String (g[1][1], 1) + " dB (old " + String (g[0][1], 1) + ")"); check (lift > 5 && lift < 13, "upward compression is active " + String (lift, 1)); }
    // Once the music plays, both followers sound alike
    { Random rnd (3); auto busy = testSignal (48000 * 6); for (int i = 0; i < busy.size(); ++i) { const float g = i / 48000 % 2 ? 0.25f : 1.0f; busy.l[(size_t) i] *= g; busy.r[(size_t) i] *= g; } for (float depth : { 0.395f, 1.0f }) { const auto a = ott (busy, false, 1, 1, depth), b = ott (busy, true, 1, 1, depth); const float loud = dB (rms (b, 96000, 144000) / rms (a, 96000, 144000)), soft = dB (rms (b, 148000, 192000) / rms (a, 148000, 192000)); say ("drums and saw, Depth " + String (depth, 2) + ": clean against old " + String (loud, 2) + " dB (loud part), " + String (soft, 2) + " dB (quiet part), peaks " + String (dB (peak (a, 48000)), 1) + " / " + String (dB (peak (b, 48000)), 1) + " dBFS"); check (std::abs (loud) < 2 && std::abs (soft) < 2, "same character"); } }
    // Flipping the switch while a note plays
    for (const float to : { 1.0f, 0.0f }) { One o ("multi"); o.set ("safe", 0); o.set ("linenv", 1 - to); o.set ("depth", 1); o.sync(); const auto in = sine (110, 72000, 0.1f); Sig y (in.size()); Host h; o.p->setPlayHead (&h); for (int i = 0; i + 256 <= in.size(); i += 256) { if (i == 48128) o.m->find ("linenv")->setBase (to); AudioBuffer<float> b (4, 256); b.clear(); b.copyFrom (0, 0, in.l.data() + i, 256); b.copyFrom (1, 0, in.r.data() + i, 256); MidiBuffer m; countAllocs = true; o.p->processBlock (b, m); countAllocs = false; h.advance (256); std::copy_n (b.getReadPointer (0), 256, y.l.data() + i); std::copy_n (b.getReadPointer (1), 256, y.r.data() + i); } o.p->setPlayHead (nullptr); const float before = kink (y, 40000, 48000), during = kink (y, 48000, 56000); say (String (to > 0 ? "old to clean" : "clean to old") + " while playing: sharpest bend " + String (during, 5) + " (before " + String (before, 5) + ")"); check (during < before * 1.6f + 0.0005f, "no click when switching " + String (during, 5)); }
    for (double sr : { 44100.0, 96000.0, 192000.0 }) { const auto o = note (220, 0.25f, 0); const auto y = ott (o.in, true, 1, 1, 1, sr); check (finite (y) && dB (peakIn (y, o.at, o.at + (int) (sr * 0.05)) / 0.25f) < 3, "clean at " + String (sr)); }
    { One a ("multi"), b ("multi"); b.set ("linenv", 0); b.set ("safe", 0); a.set ("safe", newest ? 1.0f : 0.0f); a.sync(); b.sync(); const auto in = testSignal (48000 * 4); auto cost = [&] (One& o) { double best = 1.0e9; for (int k = 0; k < 5; ++k) { const double t0 = Time::getMillisecondCounterHiRes(); o.go (in, 512); best = jmin (best, Time::getMillisecondCounterHiRes() - t0); } return best / 40; }; const double x = cost (a), y = cost (b); say ("OTT load: old " + String (y, 2) + " %, clean " + String (x, 2) + " %"); timing (x < y + 0.6, "load"); }
    check (allocs == 0, "no allocation on the audio thread");
}
