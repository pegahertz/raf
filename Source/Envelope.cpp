#include "Envelope.h"
#include "Dsp.h"
#include "ValueText.h"

const juce::StringArray& Envelope::noteNames()
{
    static const juce::StringArray n { "0", "1/64", "1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2", "1 Bar", "2 Bar", "4 Bar" };
    return n;
}

double Envelope::noteBeats (int i)
{
    static const double b[] { 0, 0.0625, 0.125, 1.0 / 6, 0.25, 0.375, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1, 1.5, 2, 4, 8, 16 };
    return b[juce::jlimit (0, 15, i)];
}

double Envelope::seconds (float n, bool isSync, double bpm)
{
    n = juce::jlimit (0.0f, 1.0f, n);
    return isSync ? noteBeats (juce::roundToInt (n * 15.0f)) * 60.0 / bpm : 0.001 * minMs * std::pow ((double) maxMs / minMs, (double) n);
}

float Envelope::nearestNorm (double sec, bool toSync, double bpm)
{
    if (! toSync) return (float) (std::log (juce::jlimit ((double) minMs, (double) maxMs, sec * 1000.0) / minMs) / std::log ((double) maxMs / minMs));
    int best = 0; double bd = 1.0e9;
    for (int i = 0; i < 16; ++i) { const double d = std::abs (noteBeats (i) * 60.0 / bpm - sec); if (d < bd - 1.0e-9) { bd = d; best = i; } }
    return (float) best / 15.0f;
}

Envelope::Envelope()
{
    auto isSync = [this] { return params.getObjectPointerUnchecked (sync)->base.load() >= 0.5f; };
    auto time = [this, isSync] (const char* pid, const char* nm, float defMs, int defNote)
    {
        auto p = P::log (pid, nm, minMs, maxMs, defMs, "ms"); p.showValue = true;
        p.textFn = [isSync] (float n)
        {
            if (isSync()) return noteNames()[juce::roundToInt (juce::jlimit (0.0f, 1.0f, n) * 15.0f)];
            const double ms = seconds (n, false, 120) * 1000.0;
            return ms >= 1000 ? juce::String (ms / 1000.0, 2) + "s" : fixedText (ms, ms < 9.95 ? 1 : 0) + "ms";
        };
        p.parseFn = [this, isSync] (const juce::String& text) -> std::optional<float>
        {
            if (isSync())
                for (int i = 0; i < 16; ++i)
                    if (ValueText::clean (noteNames()[i]) == ValueText::clean (text)) return (float) i / 15.0f;

            // A typed ms/s value also goes to the nearest note in Sync mode
            const auto q = ValueText::quantity (text);
            if (! q || (q->unit != ValueText::Unit::none && q->unit != ValueText::Unit::ms)) return {};
            return nearestNorm (q->value * 0.001, isSync(), bpmUi.load());
        };
        p.stepsFn = [isSync] { return isSync() ? 16 : 0; };
        p.defaultFn = [isSync, defMs, defNote] { return isSync() ? (float) defNote / 15.0f : nearestNorm (defMs * 0.001, false, 120); };
        return p;
    };

    add (P::toggle ("sync", "Sync", false));
    add (time ("att", "Attack", 5, 0)); add (time ("hold", "Hold", 0.5f, 0)); add (time ("dec", "Decay", 250, 10));
    auto su = P::pct ("sus", "Sustain", 0); su.showValue = true; add (su);
    add (time ("rel", "Release", 200, 7));
    auto tg = P::choice ("trig", "Trigger", { "Audio", "MIDI", "Loop", "Beat" }, 0);
    tg.choiceHints = { "Audio: level crosses threshold", "MIDI: note on", "Loop: repeat forever", "Beat / Song Sync: locked to FL tempo" }; add (tg);
    auto th = P::lin ("thr", "Threshold", -60, 0, -24, "dB").cond ("trig", trigAudio); th.showValue = true; add (th);
    add (P::div ("every", "Every", 8).cond ("trig", trigBeat)); add (P::choice ("src", "Source", { "Input", "Sidechain" }, 0).cond ("trig", trigAudio)); add (P::pct ("depth", "Depth", 1));

    params[sync]->onUserToggle = [this] { convertTimes(); };
}

// Switching to Sync turns ms values into the nearest note, switching back turns notes into ms: the sound does not jump
void Envelope::convertTimes()
{
    const bool now = params[sync]->base >= 0.5f; const double bpm = bpmUi.load();
    for (int i : { (int) att, (int) hold, (int) dec, (int) rel }) params[i]->setBase (nearestNorm (seconds (params[i]->base, now, bpm), ! now, bpm));
}

bool Envelope::Trigger::tick (float peak, float thresholdDb, float dt)
{
    env = juce::jmax (peak, env * std::exp (-dt / 0.03f)); const float th = dsp::db (thresholdDb + 0.001f);
    if (! high && env > th) { high = true; return true; }
    if (high && env < th * 0.6f) high = false;
    return false;
}

void Envelope::reset() { stage = 0; t = 0; lvl = l0 = 0; lastCycle = -1.0e18; at = {}; posUi = -1; }

float Envelope::tick (const ModContext& c)
{
    bpmUi.store ((float) c.bpm, std::memory_order_relaxed);
    auto e = shapeFrom ([this] (int i) { return params.getObjectPointerUnchecked (i)->eff; }, c.bpm);
    const double dt = c.n / c.sampleRate; const int mode = ch (trig); double pos = -1;

    if (mode == trigBeat)
    {
        // The position is computed straight from the song: no drift when seeking or looping
        const double beats = juce::jmax (0.001, e.beats (e.period)), cyc = c.ppq / beats, idx = std::floor (cyc + 1.0e-7), x = juce::jmax (0.0, cyc - idx) * e.period;
        if (! juce::exactlyEqual (idx, lastCycle)) { lastCycle = idx; l0 = lvl; hits.fetch_add (1, std::memory_order_relaxed); }
        lvl = x < e.a ? l0 + (1 - l0) * (float) (x / e.a) : e.level (x); pos = x; stage = 0; t = 0;
    }
    else
    {
        lastCycle = -1.0e18; const bool loop = mode == trigLoop; if (loop) e.d = juce::jmax (e.d, 0.001);
        bool fire = false, gate = false;
        if (mode == trigAudio) { fire = at.tick (ch (src) ? c.sidePeak : c.inPeak, v (thr), (float) dt); gate = at.high; } else if (mode == trigMidi) { fire = c.noteOn; gate = c.heldNotes > 0; } else fire = stage == 0;
        if (fire) { stage = 1; t = 0; l0 = lvl; hits.fetch_add (1, std::memory_order_relaxed); }
        else if (((mode == trigMidi && stage >= 1) || stage == 4) && stage <= 4 && ! gate && ! loop) { stage = 5; t = 0; l0 = lvl; }

        for (bool again = true; again;)
        {
            again = false;
            switch (stage)
            {
                case 1: if (t >= e.a) { t -= e.a; stage = 2; again = true; } else { lvl = l0 + (1 - l0) * (float) (t / e.a); pos = t; } break;
                case 2: if (t >= e.h) { t -= e.h; stage = 3; again = true; } else { lvl = 1; pos = e.a + t; } break;
                case 3:
                    if (t < e.d) { lvl = e.s + (1 - e.s) * EnvelopeShape::fall (t / e.d); pos = e.a + e.h + t; break; }
                    t -= e.d; again = true; l0 = e.s;
                    if (loop) { stage = 1; hits.fetch_add (1, std::memory_order_relaxed); } else if (gate) { stage = 4; t = 0; } else stage = 5;
                    break;
                case 4: lvl = e.s; pos = e.ahd(); break;
                case 5: if (t >= e.r || l0 < 0.0005f) { lvl = 0; stage = 0; } else { lvl = l0 * EnvelopeShape::fall (t / e.r); pos = e.ahd() + t; } break;
                default: lvl = 0; break;
            }
        }
        if (stage != 0) t += dt;
    }
    phaseUi.store (lvl, std::memory_order_relaxed); posUi.store ((float) pos, std::memory_order_relaxed);
    return lvl * v (depth);
}
