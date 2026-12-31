// Pictures of single modules for the web site: every card, and the large editors without the rest of the window.
// RAF_SCENES: "editors", "mods", or "0/4" for a quarter of the cards; nothing for all. "clip:proeq" (or spect, grain, tshape): a video of that editor
#include "ProEqView.h"
#include "UiKit.h"
#include "Round3Kit.h"
#include "SiteClip.h"

namespace
{
using Values = std::vector<std::pair<const char*, float>>;
struct Scene { Values values; std::vector<const char*> moved; };      // moved: knobs with a modulation ring

Scene sceneOf (const String& type)
{
    static const std::map<String, Scene> all {
        { "filter", { { { "cut", 1400 }, { "res", 0.45f }, { "drive", 8 } }, { "cut", "res" } } }, { "ladder", { { { "cut", 620 }, { "res", 0.55f }, { "drive", 14 } }, { "cut" } } },
        { "eq3", { { { "lg", 5 }, { "mg", -4 }, { "hg", 3 } }, { "mg" } } }, { "formant", { { { "vowel", 0.45f }, { "shift", 3 } }, { "vowel" } } },
        { "comb", { { { "freq", 330 }, { "spread", 5 } }, { "freq" } } }, { "reson", { { { "chord", 4 }, { "decay", 2400 } }, { "damp" } } }, { "disp", { { { "amt", 24 }, { "pinch", 3 } }, { "freq" } } },
        { "dist", { { { "type2", 1 }, { "drive", 18 }, { "out", -7 } }, { "drive", "bias" } } }, { "crush", { { { "rate", 7000 }, { "bits", 7 }, { "jit", 0.3f } }, { "rate" } } }, { "erosion", { { { "mode", 2 }, { "amt", 0.55f }, { "freq", 5200 }, { "width", 1.6f } }, { "freq", "amt" } } },
        { "comp", { { { "mode", 1 }, { "thr", -26 }, { "ratio", 6 }, { "gain", 6 } }, { "thr" } } }, { "multi", { { { "depth", 0.7f }, { "lg", 2 } }, { "depth" } } }, { "limit", { { { "gain", 9 }, { "ceil", -1 } }, { "gain" } } },
        { "gate", { { { "thr", -30 }, { "range", -40 } }, { "hold" } } }, { "trans", { { { "att", 0.6f }, { "sus", -0.3f } }, { "att" } } }, { "tgate", { { { "swing", 0.2f } }, { "gate" } } },
        { "chorus", { { { "depth", 0.55f } }, { "rate" } } }, { "flanger", { { { "fb", 0.7f }, { "tz", 1 } }, { "depth" } } }, { "phaser", { { { "stages", 3 } }, { "freq" } } },
        { "pitch", { { { "semi", 7 }, { "mix", 0.6f } }, { "mix" } } }, { "fshift", { { { "shift", 0.35f } }, { "shift" } } }, { "ring", { { { "freq", 420 } }, { "freq" } } },
        { "delay", { { { "mode", 1 }, { "fb", 0.55f }, { "duck", 0.4f } }, { "fb" } } }, { "reverb", { { { "mode", 3 }, { "size", 0.75f }, { "mix", 0.4f }, { "duck", 0.3f } }, { "mix" } } },
        { "grain", { { { "spray", 0.5f }, { "pos", 900 }, { "dens", 45 }, { "pan", 1 }, { "prnd", 0.7f }, { "size", 160 }, { "rev", 0.3f } }, { "pos" } } }, { "vari", { {}, {} } },
        { "tshape", { { { "tpat", 5 }, { "vpat", 3 } }, { "tmix" } } }, { "spect", { { { "scale", 2 }, { "root", 9 }, { "blur", 0.25f }, { "gate", -66 } }, { "blur" } } },
        { "stutter", { { { "on", 1 }, { "decay", 0.3f }, { "pitch", -2 } }, { "gate" } } }, { "revers", { {}, { "mix" } } }, { "tape", { { { "down", 900 } }, { "down" } } },
        { "gain", { { { "gain", -3 } }, { "gain" } } }, { "stereo", { { { "width", 1.4f }, { "mono", 140 } }, { "width" } } } };
    const auto f = all.find (type); return f != all.end() ? f->second : Scene {};
}
void savePng (const Image& im, const File& f) { f.deleteFile(); FileOutputStream os (f); PNGImageFormat().writeImageToStream (im, os); check (im.isValid(), f.getFileName()); std::cout << "param " << f.getFileName() << " " << im.getWidth() << "x" << im.getHeight() << std::endl; }
void sound (int64 i, double q, float& l, float& r)
{
    float a = 0, b = 0; beat (i, q, a, b); const float s = 0.07f * saw (i, 110) + 0.05f * saw (i, 220.7) + 0.04f * saw (i, 329.6) + 0.03f * saw (i, 440.9), w = 0.03f * saw (i, 660.5);
    l = 0.7f * a + s + w; r = 0.7f * b + s - w;
}
void apply (Module& m, const Scene& s) { for (auto& [id, v] : s.values) { auto* p = m.find (id); check (p != nullptr, m.type + " has " + id); if (p != nullptr) p->setValue (v); } }

void cards (const File& out, int part, int parts)
{
    int at = 0;
    for (auto& info : getModuleRegistry())
    {
        if (at++ % parts != part) continue;
        auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, info.type); const auto s = sceneOf (info.type); apply (*m, s); for (int l = 1; l < 4; ++l) r.addInternal (l, -1, "gain");
        if (auto* q = dynamic_cast<ProEq*> (m.get())) { band (*q, 0, eq::lowCut, 32, 0, 0.707f); band (*q, 1, eq::bell, 90, 5, 1.1f, true); band (*q, 2, eq::bell, 420, -6, 1.3f); band (*q, 3, eq::bell, 2600, 4, 1.6f); band (*q, 4, eq::highShelf, 8200, 5, 0.707f); q->selected = 2; }
        const char* sources[] { "lfo", "env" }; int n = 0; for (auto* id : s.moved) { auto x = r.addModulator (sources[n % 2]); check (m->find (id) != nullptr, info.type + " has " + id); if (m->find (id) != nullptr) r.connect (x->id, m->id, id, n % 2 ? -0.2f : 0.22f); ++n; }
        r.changed(); r.resetHistory(); p->uiCompact = false; p->uiWidth = 1280; p->uiHeight = 900; Desk d (*p); pump (60);
        Tape t (*p); for (int i = 0; i < 130; ++i) { t.go (3, sound, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); pump (9); }
        ModuleCard* card = nullptr; for (auto* c : d.all<ModuleCard>()) if (c->module == m) card = c; check (card != nullptr, info.type + ": card"); if (card == nullptr) continue;
        int end = 0; for (auto* c : card->getChildren()) if (c->isVisible()) end = jmax (end, c->getBottom()); card->setSize (card->getWidth(), end + 6);      // without the empty rows below
        savePng (card->createComponentSnapshot (card->getLocalBounds(), true, 2.5f), out.getChildFile ("m-" + info.type + ".png"));
    }
}

void modulators (const File& out)
{
    for (const String type : { "lfo", "env", "steps", "pitch" })
    {
        auto p = make(); auto& r = p->rack; auto f = r.addInternal (0, -1, "filter"); auto x = r.addModulator (type); if (type == "lfo") { x->find ("mseg")->setBase (1); x->find ("div")->setValue (8); x->mseg()->set ({ { 0, 0.1f, 0.3f }, { 0.22f, 0.9f, -0.4f }, { 0.45f, 0.35f, 0 }, { 0.62f, 0.75f, 0.5f }, { 1, 0.1f, 0 } }); }
        if (type == "env") { x->find ("att")->setValue (18); x->find ("dec")->setValue (260); x->find ("sus")->setValue (0.35f); } if (type == "pitch") { x->find ("min")->setValue (60); x->find ("max")->setValue (1000); }
        r.connect (x->id, f->id, "cut", 0.3f); r.changed(); r.resetHistory(); p->uiCompact = false; p->uiWidth = 1280; p->uiHeight = 800; Desk d (*p); pump (60);
        const auto tune = [] (int64 i, double q, float& l, float& r) { const double u = std::fmod (q, 1.0); static const double hz[] { 110, 146.8, 164.8, 220 }; l = r = (float) (0.4 * std::exp (-u * 3)) * (0.7f * tone (i, hz[(int) q & 3]) + 0.3f * tone (i, 2 * hz[(int) q & 3])); };
        Tape t (*p); for (int i = 0; i < 130; ++i) { t.go (3, tune, 0); dynamic_cast<Timer*> (d.ed.get())->timerCallback(); pump (9); }
        for (auto* c : d.all<ModulatorCard>()) savePng (c->createComponentSnapshot (c->getLocalBounds(), true, 2.5f), out.getChildFile ("s-" + type + ".png"));
    }
}

void editors (const File& out, const String& clip = {})      // clip: a video of this editor instead of the pictures
{
    for (const String type : { "proeq", "spect", "grain", "tshape" })
    {
        if (clip.isNotEmpty() && clip != type) continue;
        auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, type); apply (*m, sceneOf (type)); const bool eqs = type == "proeq";
        if (auto* q = dynamic_cast<ProEq*> (m.get())) { band (*q, 0, eq::lowCut, 28, 0, 0.707f); band (*q, 1, eq::bell, 62, 1.5f, 2.2f, true, true); band (*q, 2, eq::bell, 330, -3.5f, 1.3f); band (*q, 3, eq::bell, 2600, 3, 1.6f); band (*q, 4, eq::highShelf, 8200, 3.5f, 0.707f); q->param (1, ProEq::range).setValue (-10); q->selected = 1; q->analyzer = 1; }
        r.changed(); r.resetHistory(); p->uiCompact = false; p->uiWidth = 1080; p->uiHeight = 700; Desk d (*p); d.raf().toggleEditor (m.get()); pump (80); auto* e = d.raf().getEditor(); check (e != nullptr, type + ": editor"); if (e == nullptr) continue;
        auto tick = [&] { dynamic_cast<Timer*> (d.ed.get())->timerCallback(); };
        if (clip.isNotEmpty())
        {
            const auto film = [&] (const std::function<void()>& play) { for (int i = 0; i < 125; ++i) { play(); tick(); pump (1); } recordClip (d, *e, out.getChildFile ("e-" + type + ".mp4"), 1.5f, 750000, play, [&] (double x)
            {
                const auto wave = [x] (double turns, double at) { return (float) std::sin (MathConstants<double>::twoPi * (turns * x + at)); };
                if (auto* q = dynamic_cast<ProEq*> (m.get())) { q->param (3, ProEq::freq).setValue (2600 * std::pow (2.0f, 1.1f * wave (1, 0))); q->param (3, ProEq::gain).setValue (3 + 4 * wave (2, 0)); q->param (2, ProEq::gain).setValue (-3.5f - 3 * wave (1, 0)); }
                if (type == "grain") { m->find ("pos")->setValue (1500 - 1000 * std::cos (6.2831853f * (float) x)); m->find ("spray")->setValue (0.5f + 0.3f * wave (1, 0)); }
                if (type == "spect") { m->find ("shift")->setValue (3 * wave (1, 0)); m->find ("blur")->setValue (0.25f + 0.2f * wave (2, 0)); }
            }); };
            if (eqs) { SideTape t (*p); film ([&] { t.go (3, 0); }); } else { Tape t (*p); film ([&] { t.go (3, sound, 0); }); } continue;
        }
        if (eqs) { SideTape t (*p); for (int i = 0; i < 190; ++i) { t.go (3, 0); tick(); pump (6); } } else { Tape t (*p); for (int i = 0; i < 190; ++i) { t.go (3, sound, 0); tick(); pump (9); } }
        savePng (e->createComponentSnapshot (e->getLocalBounds(), true, 2.0f), out.getChildFile ("e-" + type + ".png"));
    }
}
}

void siteCards (const String& dir)
{
    const File out (dir); out.createDirectory(); const String want = SystemStats::getEnvironmentVariable ("RAF_SCENES", {});
    if (want.startsWith ("clip:")) { hostBpm = 120; editors (out, want.substring (5)); return; }
    if (want.isEmpty() || want == "editors") editors (out);
    if (want.isEmpty() || want == "mods") modulators (out);
    if (want != "editors" && want != "mods") cards (out, want.isEmpty() ? 0 : want.getIntValue(), want.isEmpty() ? 1 : want.fromFirstOccurrenceOf ("/", false, false).getIntValue());
}