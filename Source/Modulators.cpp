#include "Modulators.h"
#include "Envelope.h"
#include "Mseg.h"
#include "PitchTracker.h"
#include "Dsp.h"

using namespace dsp;

namespace
{
// Triggers once when the sound crosses the threshold (with hysteresis)
struct AudioTrigger
{
    bool high = false; float env = 0;
    bool tick (float peak, float thresholdDb, float dt)
    {
        env = juce::jmax (peak, env * std::exp (-dt / 0.03f));
        const float t = db (thresholdDb + 0.001f);
        if (! high && env > t) { high = true; return true; }
        if (high && env < t * 0.6f) high = false;
        return false;
    }
};

struct Lfo : Modulator
{
    enum { shape, sync, rate, div, trig, phase, smooth, uni, thr, custom, depth };
    double ph = 0; float held = 0, nextR = 0, sm = 0; Rng rng; AudioTrigger at; bool first = true; Mseg curve; Mseg::Reader drawn;
    Lfo()
    {
        add (P::choice ("shape", "Shape", { "Sine", "Tri", "Saw", "Ramp", "Square", "S&H", "Random" }, 0).alt ("mseg", { "Custom (MSEG)" }));
        add (P::toggle ("sync", "Sync", true));
        add (P::log ("rate", "Rate", 0.02f, 60, 1, "Hz").cond ("sync", 0).twin ("div")); add (P::div ("div", "Rate", 8).cond ("sync", 1).twin ("rate"));
        add (P::choice ("trig", "Trigger", { "Song", "Free", "MIDI", "Audio" }, 0));
        add (P::lin ("phase", "Phase", 0, 360, 0)); add (P::pct ("smooth", "Smooth", 0)); add (P::toggle ("uni", "Unipolar", false));
        add (P::lin ("thr", "Threshold", -60, 0, -24, "dB").cond ("trig", 3)); add (P::toggle ("mseg", "Custom", false).hide()); add (P::pct ("depth", "Depth", 1));
        curve.read (drawn);      // the reader must never be empty: this shape is used if the first read coincides with an edit
        // On the first switch to Custom the drawing starts from the ready-made wave selected at that moment
        params[custom]->onUserToggle = [this] { static const int from[] { Mseg::sine, Mseg::triangle, Mseg::sawDown, Mseg::rampUp, Mseg::square, Mseg::triangle, Mseg::triangle }; if (params[custom]->base < 0.5f && curve.isDefault()) { const int s = (int) params[shape]->def.toValue (params[shape]->base); if (s != 1) curve.set (Mseg::preset (from[juce::jlimit (0, 6, s)])); } };
    }
    Mseg* mseg() override { return &curve; }
    void saveExtra (juce::ValueTree& t) const override { if (! curve.isDefault()) t.setProperty ("points", curve.toText(), nullptr); if (curve.grid != 16) t.setProperty ("grid", curve.grid, nullptr); }
    void loadExtra (const juce::ValueTree& t) override { const auto p = t["points"].toString(); if (p != curve.toText()) curve.fromText (p); const int g = t.getProperty ("grid", 16); curve.grid = g == 4 || g == 8 || g == 0 ? g : 16; }
    void reset() override { ph = 0; sm = 0; first = true; at = {}; }
    static float wave (int s, float p)
    {
        switch (s)
        {
            case 0: return std::sin (twoPi * p);
            case 1: { float q = p + 0.25f; q -= std::floor (q); return 1 - 4 * std::abs (q - 0.5f); }
            case 2: return 1 - 2 * p;
            case 3: return 2 * p - 1;
            case 4: return p < 0.5f ? 1.0f : -1.0f;
            default: return 0;
        }
    }
    float shapeAt (float p) const override
    {
        // UI: reads base values, does not touch the audio thread
        const int s = (int) params[shape]->def.toValue (params[shape]->base.load());
        p += params[phase]->base.load(); p -= std::floor (p); if (params[custom]->base >= 0.5f) return curve.valueAt (p) * 2 - 1;
        if (s >= 5)
        {
            static const float r[9] { 0.3f, -0.7f, 0.9f, -0.2f, 0.6f, -0.9f, 0.1f, 0.75f, 0.3f }; const float x = p * 8; const int i = juce::jmin (7, (int) x); const float f = x - (float) i;
            return s == 5 ? r[i] : r[i] + (r[i + 1] - r[i]) * f * f * (3 - 2 * f);
        }
        return wave (s, p);
    }
    float tick (const ModContext& c) override
    {
        const float dt = (float) (c.n / c.sampleRate); const int t = ch (trig), s = ch (shape); const bool isSync = on (sync), isDrawn = on (custom); if (isDrawn) curve.read (drawn);
        const double prev = ph; const double beats = SyncDiv::beats (ch (div));
        const bool fire = t == 2 ? c.noteOn : t == 3 ? at.tick (c.inPeak, v (thr), dt) : false;
        if (t == 0 && isSync && c.playing) { ph = c.ppq / beats; ph -= std::floor (ph); }
        else { ph += dt * (isSync ? c.bpm / 60.0 / beats : (double) v (rate)); ph -= std::floor (ph); }
        if (fire) ph = 0;
        if (first || fire || ph < prev - 1.0e-9) { if (first) nextR = rng.bip(); held = nextR; nextR = rng.bip(); first = false; }
        float p = (float) ph + v (phase) / 360.0f; p -= std::floor (p); phaseUi.store ((float) ph);
        const float f = (float) ph; float o = isDrawn ? drawn.at (p) * 2 - 1 : s == 5 ? held : s == 6 ? held + (nextR - held) * f * f * (3 - 2 * f) : wave (s, p);
        const float k = v (smooth); if (k > 0.001f) sm += (o - sm) * (1 - std::exp (-dt / (0.25f * k * k + 0.0005f))); else sm = o;
        return (on (uni) ? 0.5f + 0.5f * sm : sm) * v (depth);
    }
};

struct Follower : Modulator
{
    enum { src, gain, att, rel, thr, depth }; float e = 0;
    Follower() { add (P::choice ("src", "Source", { "Input", "Sidechain" }, 0)); add (P::lin ("gain", "Gain", -24, 36, 0, "dB")); add (P::log ("att", "Attack", 0.5f, 500, 5, "ms")); add (P::log ("rel", "Release", 5, 3000, 120, "ms")); add (P::lin ("thr", "Floor", -80, 0, -80, "dB")); add (P::pct ("depth", "Depth", 1)); }
    void reset() override { e = 0; }
    float tick (const ModContext& c) override
    {
        const float ms = (float) (c.n / c.sampleRate * 1000), x = juce::jlimit (0.0f, 1.0f, (ch (src) ? c.sidePeak : c.inPeak) * db (v (gain))), f = db (v (thr) + 0.001f), y = juce::jmax (0.0f, x - f) / juce::jmax (0.001f, 1 - f);
        e += (y - e) * (1 - std::exp (-ms / v (y > e ? att : rel))); phaseUi.store (e); return e * v (depth);
    }
};

struct Steps : Modulator
{
    enum { len, sync, rate, div, glide, trig, bi, first, depth = first + kSeqSteps }; double pos = 0; AudioTrigger at;
    Steps()
    {
        auto ld = P::lin ("len", "Steps", 1, 32, 16); ld.textFn = [] (float x) { return juce::String (juce::roundToInt (1 + 31 * x)); }; add (ld);
        add (P::toggle ("sync", "Sync", true)); add (P::log ("rate", "Rate", 0.1f, 100, 8, "Hz").cond ("sync", 0).twin ("div")); add (P::div ("div", "Step Len", 14).cond ("sync", 1).twin ("rate"));
        add (P::pct ("glide", "Glide", 0)); add (P::choice ("trig", "Trigger", { "Song", "Free", "MIDI", "Audio" }, 0)); add (P::toggle ("bi", "Bipolar", false));
        for (int i = 0; i < kSeqSteps; ++i) { const auto id = "s" + juce::String (i); auto d = P::pct (id.toRawUTF8(), "Step", (i % 4) == 0 ? 1.0f : (i % 2) == 0 ? 0.5f : 0.15f); add (d.hide()); } add (P::pct ("depth", "Depth", 1));
    }
    void reset() override { pos = 0; at = {}; }
    float tick (const ModContext& c) override
    {
        const int L = juce::jlimit (1, kSeqSteps, juce::roundToInt (v (len))), t = ch (trig); const float dt = (float) (c.n / c.sampleRate); const double beats = SyncDiv::beats (ch (div));
        if (t == 0 && on (sync) && c.playing) pos = c.ppq / beats; else pos += dt * (on (sync) ? c.bpm / 60.0 / beats : (double) v (rate));
        if ((t == 2 && c.noteOn) || (t == 3 && at.tick (c.inPeak, -24, dt))) pos = 0;
        pos -= std::floor (pos / L) * L; const int i = juce::jlimit (0, L - 1, (int) pos); const float f = (float) (pos - i), g = v (glide);
        const float x = glided (v (first + i), v (first + (i + 1) % L), f, g);
        phaseUi.store ((float) (pos / L)); return (on (bi) ? x * 2 - 1 : x) * v (depth);
    }
    // The last Glide portion of a step slides towards the next one
    static float glided (float a, float b, float f, float g) { return g <= 0.001f || f < 1 - g ? a : a + (b - a) * (f - (1 - g)) / g; }
    float shapeAt (float p) const override      // UI: 0..1, same calculation as tick
    {
        auto base = [this] (int i) { auto* q = params.getObjectPointerUnchecked (i); return q->def.toValue (q->base.load()); }; const int L = juce::jlimit (1, kSeqSteps, juce::roundToInt (base (len))); const float x = p * (float) L; const int i = juce::jlimit (0, L - 1, (int) x); return glided (base (first + i), base (first + (i + 1) % L), x - (float) i, base (glide));
    }
};

struct Midi : Modulator
{
    enum { src, smooth, bi, depth }; float z = 0;
    Midi() { add (P::choice ("src", "Source", { "Note", "Velocity", "Mod Whl", "Pitch Bd", "Gate" }, 0)); add (P::log ("smooth", "Smooth", 1, 2000, 1, "ms")); add (P::toggle ("bi", "Bipolar", false)); add (P::pct ("depth", "Depth", 1)); }
    float tick (const ModContext& c) override
    {
        float x = 0; switch (ch (src)) { case 0: x = c.note / 127.0f; break; case 1: x = c.velocity; break; case 2: x = c.modWheel; break; case 3: x = 0.5f + 0.5f * c.pitchBend; break; default: x = c.heldNotes > 0 ? 1.0f : 0.0f; break; }
        z += (x - z) * (1 - std::exp (-(float) (c.n / c.sampleRate * 1000) / v (smooth))); phaseUi.store (z); return (on (bi) ? z * 2 - 1 : z) * v (depth);
    }
};

template <typename T> ModulatorInfo info (const char* type, const char* name, const char* hint)
{
    const juce::String t (type), nm (name);
    return { t, nm, tr (hint), [t, nm] () -> Modulator* { auto* m = new T(); m->type = t; m->name = nm; return m; } };
}
} // namespace

const std::vector<ModulatorInfo>& getModulatorRegistry()
{
    static const std::vector<ModulatorInfo> list {
        info<Lfo>      ("lfo",    "LFO",       "Repeating wave, free or tempo synced"),
        info<Envelope> ("env",    "Envelope",  "Triggered by audio, MIDI or the beat"),
        info<Follower> ("follow", "Follower",  "Follows the signal level"),
        info<Steps>    ("steps",  "Step Seq",  "Drawable step pattern"),
        info<PitchTracker> ("pitch", "Pitch Tracker", "Follows the note of the input or sidechain"),
        info<Midi>     ("midi",   "MIDI",      "Note, velocity, mod wheel, pitch bend") };
    return list;
}

Modulator::Ptr createModulator (const juce::String& type)
{
    for (auto& i : getModulatorRegistry()) if (i.type == type) return i.create();
    return nullptr;
}
