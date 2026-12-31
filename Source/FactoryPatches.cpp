#include "Presets.h"

namespace
{
using Vals = std::initializer_list<std::pair<const char*, float>>;

void set (Node& n, Vals v) { for (auto& [id, x] : v) { auto* p = n.find (id); jassert (p != nullptr); if (p != nullptr) p->setValue (x); } }
int fx (Rack& r, int lane, const char* type, Vals v) { auto m = r.addInternal (lane, -1, type); set (*m, v); return m->id; }
int mod (Rack& r, const char* type, Vals v) { auto m = r.addModulator (type); set (*m, v); return m->id; }
void macro (Rack& r, int i, const char* name, float value) { r.macroNames[i] = name; r.macros->params[i]->setBase (value); }
int M (int i) { return Rack::macroSourceId (i); }
void steps (Rack& r, int id, std::initializer_list<float> v) { auto* n = r.findNode (id); int i = 0; for (float x : v) n->find ("s" + juce::String (i++))->setValue (x); n->find ("len")->setValue ((float) v.size()); }
void parallel (Rack& r, std::initializer_list<int> lanes) { for (int i : lanes) r.lane (i).link = true; r.changed(); }
void level (Rack& r, int lane, float db) { r.lane (lane).find ("gain")->setValue (db); }
}

// SyncDiv: 3=1 Bar 5=1/2 8=1/4 10=1/8D 11=1/8 14=1/16 16=1/32.  Macro amounts are in the knob's 0..1 range.
const std::vector<FactoryPreset>& getFactoryPresets()
{
    static const std::vector<FactoryPreset> list {
        { "Init", "", "Clean, empty rack", [] (Rack&) {} },

        //---------------------------------------------------------------- 808 & Bass
        { "Sub-Safe 808 Shredder", "808 & Bass", "Shreds the mids and top of an 808 while the sub stays clean and mono", [] (Rack& r) {
            r.setBands (3); r.split->find ("x1")->setValue (110); r.split->find ("x2")->setValue (1800);
            fx (r, 0, "stereo", { { "width", 0 } }); level (r, 0, 1);
            const int d = fx (r, 1, "dist", { { "type", 3 }, { "drive", 12 }, { "bias", 0.15f }, { "tone", 7000 }, { "out", -9 } }); level (r, 1, -2);
            const int f = fx (r, 2, "dist", { { "type", 6 }, { "drive", 10 }, { "tone", 9000 }, { "out", -14 } }), c = fx (r, 2, "crush", { { "rate", 26000 }, { "bits", 10 }, { "mix", 0.4f } }); level (r, 2, -4);
            const int k = fx (r, 3, "limit", { { "gain", 1 } });
            macro (r, 0, "Shred", 0.35f); macro (r, 1, "Fizz", 0.25f); macro (r, 2, "Sub", 0.5f); macro (r, 3, "Clip", 0.15f);
            r.connect (M (0), d, "drive", 0.6f); r.connect (M (0), d, "out", -0.08f); r.connect (M (1), f, "drive", 0.45f); r.connect (M (1), c, "rate", -0.35f); r.connect (M (2), r.lane (0).id, "gain", 0.09f); r.connect (M (3), k, "gain", 0.3f); } },

        { "Laser Disperser Punch", "808 & Bass", "Turns kick and 808 attacks into a laser zap; the tail stays solid", [] (Rack& r) {
            const int p = fx (r, 0, "disp", { { "freq", 140 }, { "amt", 14 }, { "pinch", 1.4f } }), t = fx (r, 0, "trans", { { "att", 0.2f }, { "speed", 12 } });
            const int d = fx (r, 1, "dist", { { "type", 0 }, { "drive", 5 }, { "out", -3 } }); fx (r, 2, "limit", {});
            const int e = mod (r, "env", { { "att", 0.5f }, { "hold", 1 }, { "dec", 90 }, { "sus", 0 }, { "rel", 60 }, { "thr", -26 } });
            macro (r, 0, "Laser", 0.35f); macro (r, 1, "Sweep", 0.4f); macro (r, 2, "Punch", 0.4f); macro (r, 3, "Drive", 0.2f);
            r.connect (M (0), p, "amt", 0.6f); r.connect (e, p, "freq", 0.3f); r.connect (M (1), p, "freq", 0.35f); r.connect (M (2), t, "att", 0.35f); r.connect (M (3), d, "drive", 0.5f); } },

        { "Wobble Bass", "808 & Bass", "Tempo-synced ladder wobble with a mono low end", [] (Rack& r) {
            const int d = fx (r, 0, "dist", { { "type", 0 }, { "drive", 14 }, { "out", -6 } }), f = fx (r, 0, "ladder", { { "cut", 180 }, { "res", 0.4f }, { "drive", 8 } });
            const int c = fx (r, 1, "chorus", { { "mix", 0.1f } }); fx (r, 1, "stereo", { { "mono", 140 } }); fx (r, 2, "limit", {});
            const int l = mod (r, "lfo", { { "div", 11 }, { "uni", 1 }, { "smooth", 0.15f } });
            macro (r, 0, "Cutoff", 0.5f); macro (r, 1, "Speed", 0); macro (r, 2, "Drive", 0.3f); macro (r, 3, "Growl", 0.3f);
            r.connect (l, f, "cut", 0.45f); r.connect (M (0), f, "cut", 0.3f); r.connect (M (1), l, "div", 0.35f); r.connect (M (2), d, "drive", 0.6f); r.connect (M (3), f, "res", 0.35f); r.connect (M (3), c, "mix", 0.4f); } },

        //---------------------------------------------------------------- Vocals
        { "Hyperpop Vocal Glitch", "Vocals", "Pitched, formant-shifted lead with rhythmic stutters and a crushed sheen", [] (Rack& r) {
            const int p = fx (r, 0, "pitch", { { "mode", 0 }, { "semi", 0 }, { "grain", 45 } }), s = fx (r, 0, "spect", { { "form", 2 } });
            const int st = fx (r, 1, "stutter", { { "div", 14 }, { "gate", 0.9f } }), c = fx (r, 1, "crush", { { "rate", 30000 }, { "bits", 12 }, { "mix", 0.35f } });
            const int d = fx (r, 2, "delay", { { "div", 11 }, { "mode", 1 }, { "fb", 0.35f }, { "lc", 350 }, { "duck", 0.6f }, { "mix", 0.12f } }); fx (r, 2, "comp", { { "thr", -20 }, { "ratio", 3 }, { "gain", 5 } });
            const int q = mod (r, "steps", { { "div", 11 } }); steps (r, q, { 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1 });
            macro (r, 0, "Pitch Up", 0.29167f); macro (r, 1, "Formant", 0.3f); macro (r, 2, "Glitch", 0.5f); macro (r, 3, "Echo", 0.3f);
            r.connect (M (0), p, "semi", 0.5f); r.connect (M (1), s, "form", 0.35f); r.connect (q, st, "on", 0.35f); r.connect (M (2), st, "on", 0.4f); r.connect (M (2), c, "rate", -0.35f); r.connect (M (3), d, "mix", 0.45f); } },

        { "Vocal Halo", "Vocals", "Wide doubles and an octave shimmer behind a dry, upfront vocal", [] (Rack& r) {
            fx (r, 1, "chorus", { { "mix", 1 }, { "rate", 0.35f }, { "depth", 0.3f }, { "delay", 18 }, { "spread", 1 } }); fx (r, 1, "filter", { { "type", 1 }, { "cut", 250 }, { "slope", 0 } }); level (r, 1, -20);
            fx (r, 2, "pitch", { { "mode", 0 }, { "semi", 12 }, { "grain", 110 } }); const int v = fx (r, 2, "reverb", { { "size", 0.9f }, { "decay", 4500 }, { "mix", 1 }, { "lc", 400 }, { "duck", 0.35f } }); level (r, 2, -26);
            const int e = fx (r, 3, "eq3", { { "hf", 8000 } }); parallel (r, { 0, 1 });
            macro (r, 0, "Doubles", 0.4f); macro (r, 1, "Shimmer", 0.35f); macro (r, 2, "Length", 0.3f); macro (r, 3, "Air", 0.3f);
            r.connect (M (0), r.lane (1).id, "gain", 0.28f); r.connect (M (1), r.lane (2).id, "gain", 0.3f); r.connect (M (2), v, "decay", 0.3f); r.connect (M (3), e, "hg", 0.2f); } },

        //---------------------------------------------------------------- Transitions
        { "One-Knob Tape Transition", "Transitions", "Macro 1 slows the tape, closes the filter and opens the space in one move", [] (Rack& r) {
            const int v = fx (r, 0, "vari", { { "speed", 1 }, { "glide", 120 }, { "win", 5 }, { "stime", 700 } }), f = fx (r, 1, "filter", { { "cut", 20000 }, { "res", 0.12f } }), w = fx (r, 1, "chorus", { { "rate", 0.5f }, { "depth", 0.25f }, { "delay", 6 }, { "mix", 0 } });
            const int d = fx (r, 2, "delay", { { "div", 10 }, { "mode", 2 }, { "fb", 0.4f }, { "hc", 5000 }, { "mix", 0 } }), s = fx (r, 2, "reverb", { { "size", 0.85f }, { "decay", 5000 }, { "lc", 220 }, { "mix", 0 } });
            macro (r, 0, "Transition", 0); macro (r, 1, "Tape Stop", 0); macro (r, 2, "Echo", 0.1f); macro (r, 3, "Wow", 0.1f);
            r.connect (M (0), v, "speed", -0.3f); r.connect (M (0), f, "cut", -0.5f); r.connect (M (0), s, "mix", 0.55f); r.connect (M (0), d, "mix", 0.3f); r.connect (M (1), v, "stop", 1); r.connect (M (2), d, "mix", 0.4f); r.connect (M (3), w, "mix", 0.8f); r.connect (M (3), w, "depth", 0.4f); } },

        { "Build-Up Riser", "Transitions", "Automate Build across 8 bars: high-pass, phaser and space rise together", [] (Rack& r) {
            const int h = fx (r, 0, "filter", { { "type", 1 }, { "cut", 20 }, { "res", 0.25f } }), p = fx (r, 0, "phaser", { { "rate", 0.15f }, { "stages", 3 }, { "mix", 0 } });
            const int g = fx (r, 1, "tgate", { { "div", 14 }, { "len", 16 }, { "gate", 0.6f }, { "rel", 25 }, { "depth", 0 } }), c = fx (r, 1, "crush", { { "rate", 48000 }, { "bits", 16 } });
            const int v = fx (r, 2, "reverb", { { "size", 0.95f }, { "decay", 6000 }, { "lc", 300 }, { "mix", 0.05f } }); fx (r, 2, "limit", {});
            macro (r, 0, "Build", 0.1f); macro (r, 1, "Gate", 0.25f); macro (r, 2, "Crush", 0); macro (r, 3, "Space", 0.15f);
            r.connect (M (0), h, "cut", 0.6f); r.connect (M (0), p, "mix", 0.5f); r.connect (M (0), v, "mix", 0.3f); r.connect (M (1), g, "depth", 1); r.connect (M (2), c, "rate", -0.6f); r.connect (M (2), c, "bits", -0.5f); r.connect (M (3), v, "mix", 0.5f); } },

        //---------------------------------------------------------------- Glitch & Granular
        { "Granular Texture Cloud", "Glitch & Granular", "Breaks any sound into a drifting stereo cloud", [] (Rack& r) {
            const int g = fx (r, 0, "grain", { { "trig", 0 }, { "size", 160 }, { "dens", 32 }, { "spray", 0.45f }, { "pan", 0.85f }, { "fb", 0.2f }, { "mix", 0.65f } }); fx (r, 1, "filter", { { "type", 1 }, { "cut", 140 }, { "slope", 0 } }); const int v = fx (r, 1, "reverb", { { "size", 0.9f }, { "decay", 6000 }, { "lc", 200 }, { "mix", 0.15f } }); level (r, 1, 4);
            const int l = mod (r, "lfo", { { "shape", 6 }, { "div", 3 }, { "uni", 1 } });
            macro (r, 0, "Cloud", 0.4f); macro (r, 1, "Scatter", 0.2f); macro (r, 2, "Freeze", 0); macro (r, 3, "Space", 0.3f);
            r.connect (M (0), g, "mix", 0.35f); r.connect (M (0), g, "size", 0.25f); r.connect (M (1), g, "prnd", 0.7f); r.connect (M (1), g, "spray", 0.4f); r.connect (M (2), g, "frz", 1); r.connect (M (3), v, "mix", 0.5f); r.connect (l, g, "pos", 0.35f); } },

        { "Trance Gate Chop", "Glitch & Granular", "Sixteenth-note chops with filter movement and a ping-pong tail", [] (Rack& r) {
            const int g = fx (r, 0, "tgate", { { "div", 14 }, { "len", 16 }, { "gate", 0.55f }, { "att", 2 }, { "rel", 20 }, { "depth", 0.4f } }), f = fx (r, 0, "filter", { { "cut", 5000 }, { "res", 0.25f } });
            const int d = fx (r, 1, "delay", { { "div", 10 }, { "mode", 1 }, { "fb", 0.4f }, { "lc", 250 }, { "mix", 0.08f } }); fx (r, 2, "reverb", { { "decay", 2200 }, { "lc", 200 }, { "mix", 0.12f } }); level (r, 0, 4);
            const int l = mod (r, "lfo", { { "shape", 1 }, { "div", 2 } });
            macro (r, 0, "Chop", 0.9f); macro (r, 1, "Tightness", 0.4f); macro (r, 2, "Filter", 0.5f); macro (r, 3, "Echo", 0.35f);
            r.connect (M (0), g, "depth", 0.6f); r.connect (M (1), g, "gate", -0.4f); r.connect (M (1), g, "rel", -0.3f); r.connect (M (2), f, "cut", 0.35f); r.connect (l, f, "cut", 0.12f); r.connect (M (3), d, "mix", 0.45f); } },

        { "Stutter Machine", "Glitch & Granular", "Sequenced repeats, tape stops and bit damage for drums and loops", [] (Rack& r) {
            const int st = fx (r, 0, "stutter", { { "div", 14 }, { "decay", 0.15f } }), cr = fx (r, 1, "crush", { { "rate", 48000 }, { "bits", 16 } }), tp = fx (r, 2, "tape", { { "down", 400 }, { "up", 60 } });
            const int s = mod (r, "steps", { { "div", 11 } }); steps (r, s, { 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1 }); const int l = mod (r, "lfo", { { "shape", 5 }, { "div", 8 }, { "uni", 1 } });
            macro (r, 0, "Stutter", 0.8f); macro (r, 1, "Crush", 0.2f); macro (r, 2, "Tape Stop", 0); macro (r, 3, "Repeat Pitch", 0);
            r.connect (s, st, "on", 0.4f); r.connect (M (0), st, "on", 0.4f); r.connect (l, st, "div", 0.12f); r.connect (M (1), cr, "rate", -0.8f); r.connect (M (1), cr, "bits", -0.6f); r.connect (M (2), tp, "stop", 1); r.connect (M (3), st, "pitch", 0.5f); } },

        //---------------------------------------------------------------- Multiband
        { "Multiband OTT Air", "Multiband", "Four-band polish: tight lows, dense mids and an open top end", [] (Rack& r) {
            r.setBands (4); r.split->find ("x1")->setValue (120); r.split->find ("x2")->setValue (900); r.split->find ("x3")->setValue (6000);
            const int a = fx (r, 0, "comp", { { "thr", -20 }, { "ratio", 3 }, { "att", 15 }, { "gain", 2 } }); fx (r, 1, "comp", { { "thr", -22 }, { "ratio", 2.5f }, { "gain", 2 } }); const int c = fx (r, 2, "trans", { { "att", 0.1f } }), h = fx (r, 3, "dist", { { "type", 7 }, { "drive", 4 }, { "out", -3 } });
            const int o = fx (r, 4, "multi", { { "depth", 0.15f } }), k = fx (r, 4, "limit", { { "gain", 0 } });
            macro (r, 0, "OTT", 0.35f); macro (r, 1, "Air", 0.3f); macro (r, 2, "Snap", 0.3f); macro (r, 3, "Loud", 0.1f);
            r.connect (M (0), o, "depth", 0.7f); r.connect (M (0), a, "thr", -0.15f); r.connect (M (1), r.lane (3).id, "gain", 0.12f); r.connect (M (1), h, "drive", 0.25f); r.connect (M (2), c, "att", 0.46f); r.connect (M (3), k, "gain", 0.25f); } },

        { "Parallel Destroyer", "Multiband", "Three filtered lanes destroyed in parallel, glued by OTT", [] (Rack& r) {
            fx (r, 0, "filter", { { "type", 0 }, { "cut", 160 } }); fx (r, 0, "dist", { { "type", 1 }, { "drive", 8 }, { "out", -4 } });
            fx (r, 1, "filter", { { "type", 2 }, { "cut", 900 }, { "res", 0.1f } }); const int d1 = fx (r, 1, "dist", { { "type", 3 }, { "drive", 18 }, { "out", -9 } });
            fx (r, 2, "filter", { { "type", 1 }, { "cut", 3000 } }); const int cr = fx (r, 2, "crush", { { "rate", 9000 }, { "bits", 7 } }), o = fx (r, 3, "multi", { { "depth", 0.15f } }); fx (r, 3, "limit", {});
            parallel (r, { 0, 1 }); macro (r, 0, "Destroy", 0.3f); macro (r, 1, "Crush", 0.3f); macro (r, 2, "Glue", 0.3f); macro (r, 3, "Low End", 0.4f);
            r.connect (M (0), d1, "drive", 0.55f); r.connect (M (1), cr, "rate", -0.6f); r.connect (M (2), o, "depth", 0.6f); r.connect (M (3), r.lane (0).id, "gain", 0.1f); } },

        //---------------------------------------------------------------- Space & Texture
        { "Spectral Freeze Wash", "Space & Texture", "Raise Freeze to hold any moment as an endless spectral pad", [] (Rack& r) {
            const int s = fx (r, 1, "spect", { { "blur", 0.35f }, { "tilt", -1 } }); fx (r, 1, "chorus", { { "rate", 0.2f }, { "depth", 0.5f }, { "mix", 0.4f } }); const int v = fx (r, 1, "reverb", { { "size", 1 }, { "decay", 9000 }, { "lc", 180 }, { "mix", 0.5f } }); level (r, 1, -18); parallel (r, { 0 });
            macro (r, 0, "Wash", 0.4f); macro (r, 1, "Freeze", 0); macro (r, 2, "Blur", 0.3f); macro (r, 3, "Prism", 0);
            r.connect (M (0), r.lane (1).id, "gain", 0.25f); r.connect (M (0), v, "decay", 0.15f); r.connect (M (1), s, "frz", 1); r.connect (M (2), s, "blur", 0.6f); r.connect (M (3), s, "prism", 0.35f); } },

        { "Ducking Space Verb", "Space & Texture", "Huge reverb and echo that step aside while you play and bloom in the gaps", [] (Rack& r) {
            const int d = fx (r, 0, "delay", { { "div", 10 }, { "mode", 1 }, { "fb", 0.4f }, { "lc", 300 }, { "hc", 6000 }, { "duck", 0.5f }, { "mix", 0.1f } }), v = fx (r, 1, "reverb", { { "size", 0.95f }, { "decay", 4200 }, { "pre", 25 }, { "lc", 220 }, { "damp", 9000 }, { "duck", 0.4f }, { "mix", 0.2f } }); fx (r, 2, "stereo", { { "width", 1.15f }, { "mono", 120 } }); level (r, 2, 4);
            macro (r, 0, "Space", 0.4f); macro (r, 1, "Duck", 0.5f); macro (r, 2, "Length", 0.35f); macro (r, 3, "Echo", 0.25f);
            r.connect (M (0), v, "mix", 0.5f); r.connect (M (1), v, "duck", 0.6f); r.connect (M (1), d, "duck", 0.5f); r.connect (M (2), v, "decay", 0.35f); r.connect (M (3), d, "mix", 0.45f); } },

        //================================================================ 2.5: the engines added in 2.3 and 2.4
        { "Poly Shimmer Choir", "Space & Texture", "Adds a fifth and an octave to chords, then dissolves them in a long hall; the dry sound stays in front", [] (Rack& r) {
            fx (r, 1, "pitch", { { "mode", 1 }, { "semi", 12 }, { "fb", 0.15f } }); fx (r, 1, "filter", { { "type", 1 }, { "cut", 500 }, { "slope", 0 } }); level (r, 1, -20);
            fx (r, 2, "pitch", { { "mode", 1 }, { "semi", 7 } }); fx (r, 2, "filter", { { "type", 1 }, { "cut", 350 }, { "slope", 0 } }); fx (r, 2, "chorus", { { "rate", 0.25f }, { "depth", 0.35f }, { "delay", 14 }, { "mix", 0.5f } }); level (r, 2, -24);
            const int v = fx (r, 3, "reverb", { { "size", 0.95f }, { "decay", 5500 }, { "pre", 20 }, { "lc", 250 }, { "damp", 9000 }, { "mix", 0.12f } }); parallel (r, { 0, 1 });
            macro (r, 0, "Shimmer", 0.5f); macro (r, 1, "Fifth", 0.35f); macro (r, 2, "Space", 0.35f); macro (r, 3, "Length", 0.3f);
            r.connect (M (0), r.lane (1).id, "gain", 0.24f); r.connect (M (0), r.lane (2).id, "gain", 0.12f); r.connect (M (1), r.lane (2).id, "gain", 0.24f); r.connect (M (2), v, "mix", 0.5f); r.connect (M (3), v, "decay", 0.35f); } },

        { "Poly Formant Vocal", "Vocals", "Moves pitch and formant separately, then a fast FET compressor and an air shelf; both knobs are neutral in the middle", [] (Rack& r) {
            const int p = fx (r, 0, "pitch", { { "mode", 2 }, { "semi", -12 }, { "form", -6 } }), c = fx (r, 1, "comp", { { "mode", 1 }, { "thr", -18 }, { "ratio", 4 }, { "hpf", 110 }, { "gain", 6 } });
            const int q = fx (r, 2, "proeq", { { "b1_on", 1 }, { "b1_type", 3 }, { "b1_freq", 90 }, { "b2_on", 1 }, { "b2_type", 0 }, { "b2_freq", 320 }, { "b2_gain", -2 }, { "b3_on", 1 }, { "b3_type", 2 }, { "b3_freq", 9000 }, { "b3_gain", 0 } }); fx (r, 2, "limit", { { "ceil", -1 } });
            macro (r, 0, "Pitch", 0.5f); macro (r, 1, "Formant", 0.6f); macro (r, 2, "Squeeze", 0.3f); macro (r, 3, "Air", 0.35f);
            r.connect (M (0), p, "semi", 0.5f); r.connect (M (1), p, "form", 0.5f); r.connect (M (2), c, "thr", -0.3f); r.connect (M (2), c, "gain", 0.08f); r.connect (M (3), q, "b3_gain", 0.15f); } },

        { "Spectral Scale Pad", "Space & Texture", "Pulls any sound onto a scale and smears it into a pad; set Scale and Root on the Spectral FX card to your song", [] (Rack& r) {
            const int s = fx (r, 0, "spect", { { "scale", 2 }, { "root", 9 }, { "lock", 1 }, { "blur", 0.3f }, { "mix", 0.45f } }); fx (r, 1, "chorus", { { "rate", 0.2f }, { "depth", 0.4f }, { "mix", 0.35f } }); fx (r, 1, "filter", { { "type", 1 }, { "cut", 90 }, { "slope", 0 } });
            const int v = fx (r, 1, "reverb", { { "size", 0.9f }, { "decay", 7000 }, { "lc", 180 }, { "mix", 0.15f } }); level (r, 1, 6);
            macro (r, 0, "Scale Lock", 0.7f); macro (r, 1, "Blur", 0.4f); macro (r, 2, "Shimmer", 0); macro (r, 3, "Space", 0.4f);
            r.connect (M (0), s, "mix", 0.55f); r.connect (M (1), s, "blur", 0.6f); r.connect (M (2), s, "prism", 0.35f); r.connect (M (3), v, "mix", 0.5f); } },

        { "Erosion Drum Grit", "Glitch & Granular", "Rough stereo noise on the top of drums, sharper hits and a hard clipper to keep them in place", [] (Rack& r) {
            const int t = fx (r, 0, "trans", { { "att", 0.15f }, { "speed", 10 } }), e = fx (r, 0, "erosion", { { "mode", 2 }, { "freq", 2500 }, { "width", 2 }, { "amt", 0.1f } }), d = fx (r, 1, "dist", { { "type", 2 }, { "drive", 1 }, { "tone", 16000 }, { "out", -3 } });
            macro (r, 0, "Grit", 0.45f); macro (r, 1, "Tone", 0.4f); macro (r, 2, "Snap", 0.4f); macro (r, 3, "Clip", 0.3f);
            r.connect (M (0), e, "amt", 0.6f); r.connect (M (1), e, "freq", 0.25f); r.connect (M (2), t, "att", 0.4f); r.connect (M (3), d, "drive", 0.25f); r.connect (M (3), d, "out", -0.08f); } },

        { "Opto Warm Vocal", "Vocals", "Low cut, slow opto levelling that ignores plosives, a little tape and an open top", [] (Rack& r) {
            const int q = fx (r, 0, "proeq", { { "b1_on", 1 }, { "b1_type", 3 }, { "b1_freq", 80 }, { "b2_on", 1 }, { "b2_type", 0 }, { "b2_freq", 220 }, { "b2_gain", -1.5f }, { "b2_q", 0.8f }, { "b3_on", 1 }, { "b3_type", 0 }, { "b3_freq", 3200 }, { "b3_gain", 1 }, { "b4_on", 1 }, { "b4_type", 2 }, { "b4_freq", 11000 }, { "b4_gain", 0 } });
            const int c = fx (r, 1, "comp", { { "mode", 2 }, { "thr", -16 }, { "ratio", 4 }, { "hpf", 130 }, { "gain", 2 } }), d = fx (r, 2, "dist", { { "type", 7 }, { "drive", 1 }, { "out", -1 }, { "tone", 18000 } });
            macro (r, 0, "Level", 0.4f); macro (r, 1, "Warmth", 0.3f); macro (r, 2, "Air", 0.35f); macro (r, 3, "Body", 0.4f);
            r.connect (M (0), c, "thr", -0.3f); r.connect (M (0), c, "gain", 0.12f); r.connect (M (1), d, "drive", 0.25f); r.connect (M (1), d, "out", -0.08f); r.connect (M (2), q, "b4_gain", 0.12f); r.connect (M (3), q, "b2_gain", 0.08f); } },

        { "Pitch-Tracked Resonator", "808 & Bass", "The filter follows the note you play, so the resonance stays in tune; made for single-note basses and leads", [] (Rack& r) {
            const int d = fx (r, 0, "dist", { { "type", 0 }, { "drive", 4 }, { "out", -7 } }), f = fx (r, 0, "filter", { { "type", 0 }, { "slope", 1 }, { "res", 0.3f }, { "mix", 0.4f } }); fx (r, 1, "limit", { { "ceil", -1 } });
            const int n = mod (r, "pitch", { { "min", 30 }, { "max", 1000 }, { "smooth", 15 } }); r.link (n, *r.findNode (f), *r.findNode (f)->find ("cut"));
            macro (r, 0, "Harmonic", 0.5f); macro (r, 1, "Resonance", 0.45f); macro (r, 2, "Drive", 0.35f); macro (r, 3, "Blend", 0.8f);
            r.connect (M (0), f, "cut", 0.4f); r.connect (M (1), f, "res", 0.5f); r.connect (M (2), d, "drive", 0.5f); r.connect (M (3), f, "mix", 0.6f); } },

        { "Dynamic Pro EQ Sculpt", "Multiband", "Dynamic bands tame mud and harshness only when they build up; Mid/Side bands keep the lows mono and open the sides", [] (Rack& r) {
            const int q = fx (r, 0, "proeq", { { "b1_on", 1 }, { "b1_type", 3 }, { "b1_freq", 130 }, { "b1_chan", 2 }, { "b2_on", 1 }, { "b2_type", 0 }, { "b2_freq", 280 }, { "b2_q", 0.9f }, { "b2_dyn", 1 }, { "b2_thr", -28 }, { "b2_range", 0 },
                { "b3_on", 1 }, { "b3_type", 0 }, { "b3_freq", 3400 }, { "b3_q", 1.2f }, { "b3_dyn", 1 }, { "b3_thr", -34 }, { "b3_range", 0 }, { "b3_att", 4 }, { "b4_on", 1 }, { "b4_type", 2 }, { "b4_freq", 7000 }, { "b4_gain", 0 }, { "b4_chan", 2 }, { "b5_on", 1 }, { "b5_type", 2 }, { "b5_freq", 12000 }, { "b5_gain", 0 }, { "b5_chan", 1 } }), w = fx (r, 1, "stereo", { { "width", 1 }, { "mono", 110 } });
            macro (r, 0, "De-Mud", 0.45f); macro (r, 1, "De-Harsh", 0.4f); macro (r, 2, "Width", 0.35f); macro (r, 3, "Air", 0.3f);
            r.connect (M (0), q, "b2_range", -0.2f); r.connect (M (1), q, "b3_range", -0.2f); r.connect (M (2), q, "b4_gain", 0.1f); r.connect (M (2), w, "width", 0.3f); r.connect (M (3), q, "b5_gain", 0.12f); } },

        { "Granular Cloud Texture", "Glitch & Granular", "Built for the X/Y Pad: X stretches the grains, Y scatters them in time, pitch and space", [] (Rack& r) {
            const int g = fx (r, 0, "grain", { { "trig", 0 }, { "size", 50 }, { "dens", 45 }, { "spray", 0.05f }, { "pan", 0.4f }, { "pos", 120 }, { "mix", 0.3f } }), s = fx (r, 1, "spect", { { "blur", 0.1f }, { "tilt", 0.5f }, { "mix", 0.35f } }); fx (r, 1, "filter", { { "type", 1 }, { "cut", 110 }, { "slope", 0 } });
            const int v = fx (r, 2, "reverb", { { "size", 0.9f }, { "decay", 5000 }, { "lc", 200 }, { "mix", 0.1f } }); level (r, 1, 5);
            macro (r, 0, "Stretch", 0.4f); macro (r, 1, "Scatter", 0.35f); macro (r, 2, "Cloud", 0.6f); macro (r, 3, "Space", 0.35f);
            r.connect (M (0), g, "size", 0.45f); r.connect (M (0), s, "blur", 0.4f); r.connect (M (1), g, "spray", 0.6f); r.connect (M (1), g, "prnd", 0.5f); r.connect (M (1), g, "pan", 0.5f); r.connect (M (2), g, "mix", 0.6f); r.connect (M (3), v, "mix", 0.5f); } },

        { "OTT Clean Punch", "Multiband", "OTT with Clean Upward: quiet detail comes up, the first hit after a gap stays as you played it", [] (Rack& r) {
            const int t = fx (r, 0, "trans", { { "att", 0.1f }, { "speed", 14 } }), o = fx (r, 1, "multi", { { "depth", 0.15f }, { "up", 0.6f }, { "down", 0.9f }, { "smooth", 1 }, { "linenv", 1 } }), d = fx (r, 2, "dist", { { "type", 1 }, { "drive", 0 }, { "out", -2 } });
            macro (r, 0, "OTT", 0.4f); macro (r, 1, "Detail", 0.4f); macro (r, 2, "Punch", 0.4f); macro (r, 3, "Clip", 0.25f);
            r.connect (M (0), o, "depth", 0.7f); r.connect (M (1), o, "up", 0.4f); r.connect (M (1), o, "hg", 0.08f); r.connect (M (2), t, "att", 0.35f); r.connect (M (3), d, "drive", 0.2f); r.connect (M (3), d, "out", -0.08f); } },

        { "Mid-Side Master Glue", "Multiband", "Centre and sides compressed on their own, mono lows and a touch of tape; start with Glue and stop when it moves", [] (Rack& r) {
            r.setBands (kMidSide); const int a = fx (r, 0, "comp", { { "mode", 0 }, { "thr", -14 }, { "ratio", 2 }, { "att", 30 }, { "rel", 160 }, { "knee", 12 }, { "hpf", 110 } }), b = fx (r, 1, "comp", { { "mode", 1 }, { "thr", -22 }, { "ratio", 2 }, { "hpf", 150 } });
            fx (r, 1, "filter", { { "type", 1 }, { "cut", 120 }, { "slope", 0 } }); const int d = fx (r, 2, "dist", { { "type", 7 }, { "drive", 0 }, { "out", 0 } }); fx (r, 2, "stereo", { { "mono", 110 } }); const int k = fx (r, 3, "limit", { { "ceil", -0.5f } });
            macro (r, 0, "Glue", 0.35f); macro (r, 1, "Width", 0.3f); macro (r, 2, "Warmth", 0.3f); macro (r, 3, "Loud", 0.1f);
            r.connect (M (0), a, "thr", -0.3f); r.connect (M (0), a, "gain", 0.06f); r.connect (M (0), b, "thr", -0.2f); r.connect (M (1), r.lane (1).id, "gain", 0.12f); r.connect (M (2), d, "drive", 0.22f); r.connect (M (2), d, "out", -0.08f); r.connect (M (3), k, "gain", 0.25f); } } };
    return list;
}
