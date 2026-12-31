#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// For text with non-ASCII characters
inline juce::String tr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

// juce::String (x, 0) prints every digit; this rounds to an integer
inline juce::String fixedText (double v, int places) { return places <= 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, places); }

inline juce::String percentText (int v) { return juce::String (v) + "%"; }

// std::isfinite cannot be trusted under /fp:fast: look at the exponent bits directly
inline bool finiteBits (float x) { juce::uint32 b; std::memcpy (&b, &x, 4); return (b & 0x7f800000u) != 0x7f800000u; }

constexpr int kStateVersion = 8;     // "version" of the saved rack; what each step changed: the upgrade functions in Rack.cpp
constexpr int kNumHostSlots = 16;    // number of free "Host Param" slots exposed to FL
constexpr int kNumLanes   = 7;
constexpr int kNumMacros  = 8;
constexpr int kChunk      = 32;      // modulation resolution (samples)
constexpr int kMaxBlock   = 1024;    // the engine's internal block size
constexpr int kMaxChunks  = kMaxBlock / kChunk;
constexpr int kMaxMods    = 24;
constexpr int kMaxSources = kNumMacros + kMaxMods;
constexpr int kSourceSlots = 3 * kMaxSources;      // per source: output, note (Pitch Tracker), depth

// Fixed node ids. Modules and modulators start at kFirstDynamicId.
constexpr int kLaneIdBase     = 1;   // 1..7
constexpr int kMasterId       = 9;
constexpr int kSplitId        = 8;   // multiband crossover frequencies
constexpr int kMidSide        = 2;   // Rack::setBands: the first lane is Mid, the second Side (3 and 4: frequency bands)
constexpr int kMacroIdBase    = 11;  // 11..18 (as a source)
constexpr int kMacroNodeId    = 20;
constexpr int kFirstDynamicId = 100;

//==============================================================================
struct SyncDiv
{
    static const juce::StringArray& names()
    {
        static const juce::StringArray n { "8 Bar", "4 Bar", "2 Bar", "1 Bar", "1/2D", "1/2", "1/2T", "1/4D", "1/4", "1/4T",
                                           "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32", "1/64" };
        return n;
    }
    static double beats (int i)
    {
        static const double b[] { 32, 16, 8, 4, 3, 2, 4.0 / 3, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.375, 0.25, 1.0 / 6, 0.125, 0.0625 };
        return b[juce::jlimit (0, 17, i)];
    }
};

//==============================================================================
enum class Scale { linear, log, choice, toggle };

struct ParamDef
{
    juce::String id, name;
    float min = 0, max = 1, def = 0;
    Scale scale = Scale::linear;
    juce::String unit;
    juce::StringArray choices;

    // Shown in the UI only while another parameter has a given value
    juce::String condId;
    int condValue = 0; juce::uint32 condMask = 0;      // condMask: for more than one value
    bool hidden = false;                 // not drawn as a knob in the UI (e.g. sequencer steps)
    std::function<juce::String (float)> textFn;   // normalised value -> text
    std::function<std::optional<float> (const juce::String&)> parseFn;   // text -> normalised value; empty if it cannot be read
    std::function<int()>   stepsFn;      // > 1: the knob snaps to this many steps (e.g. note values)
    std::function<float()> defaultFn;    // default that depends on the mode
    juce::StringArray choiceHints;       // long names shown in the menu
    bool showValue = false;              // always show the value under the name
    juce::String twinId;                 // the other knob that does the same job (Hz <-> note): a Host Param drives whichever one is visible
    juce::String altId; juce::StringArray altNames;      // choices appended to the list later: kept in a separate setting (0: none of them), so the 0..1 values of old saves and automation do not shift
    juce::String brief;                  // short name under the knob (empty: name)
    juce::StringArray choiceGroups;      // submenu titles of the choice menu; a choice with an empty one stays in the main menu
    bool noMod = false;                  // no modulator or macro can be connected (settings that change the latency)
    bool inNotes = false;                // the value is a MIDI note number: a Pitch Tracker follows it one to one

    float quantise (float n) const
    {
        const int s = stepsFn ? stepsFn() : 0; n = juce::jlimit (0.0f, 1.0f, n);
        return s > 1 ? std::round (n * (float) (s - 1)) / (float) (s - 1) : n;
    }

    bool isDiscrete() const { return scale == Scale::choice || scale == Scale::toggle; }

    float toValue (float n) const
    {
        n = juce::jlimit (0.0f, 1.0f, n);
        switch (scale)
        {
            case Scale::log:    return min * std::pow (max / min, n);
            case Scale::choice: return (float) juce::roundToInt (n * max);
            case Scale::toggle: return n >= 0.5f ? 1.0f : 0.0f;
            case Scale::linear: break;
        }
        return min + (max - min) * n;
    }

    float toNorm (float v) const
    {
        if (scale == Scale::toggle) return v >= 0.5f ? 1.0f : 0.0f;
        if (max <= min) return 0.0f;
        v = juce::jlimit (min, max, v);
        if (scale == Scale::log) return std::log (v / min) / std::log (max / min);
        return (v - min) / (max - min);
    }

    juce::String text (float n) const
    {
        if (textFn) return textFn (n);
        const float v = toValue (n);
        if (scale == Scale::choice) return choices[(int) v];
        if (scale == Scale::toggle) return v > 0.5f ? "On" : "Off";
        if (unit == "%")  return percentText (juce::roundToInt (v * 100.0f));
        if (unit == "Hz") return std::abs (v) >= 1000.0f ? juce::String (v / 1000.0f, 2) + " kHz"
                                                         : fixedText (v, std::abs (v) < 10 ? 2 : (std::abs (v) < 100 ? 1 : 0)) + " Hz";
        if (unit == "ms") return v >= 1000.0f ? juce::String (v / 1000.0f, 2) + " s" : fixedText (v, v < 10 ? 2 : 0) + " ms";
        if (unit == "dB" && v <= -59.9f) return "-inf";
        return fixedText (v, std::abs (max - min) > 60 ? 0 : (std::abs (max - min) > 8 ? 1 : 2)) + (unit.isEmpty() ? "" : " " + unit);
    }

    // Turns typed text into a normalised value (ValueText.cpp). Unreadable text returns empty, an out-of-range value goes to the nearest end
    std::optional<float> read (const juce::String& typed) const;
    float parse (const juce::String& t) const { return read (t).value_or (toNorm (0)); }      // FL has to get a number in every case

    ParamDef cond (const juce::String& otherId, int value) const { auto d = *this; d.condId = otherId; d.condValue = value; return d; }
    ParamDef condAny (const juce::String& otherId, std::initializer_list<int> values) const { auto d = *this; d.condId = otherId; d.condMask = 0; for (int x : values) d.condMask |= 1u << x; return d; }
    bool condMet (int value) const { return condMask != 0 ? ((condMask >> value) & 1u) != 0 : value == condValue; }
    ParamDef hide() const { auto d = *this; d.hidden = true; return d; }
    ParamDef fixed() const { auto d = *this; d.noMod = true; return d; }
    ParamDef twin (const char* otherId) const { auto d = *this; d.twinId = otherId; return d; }
    ParamDef alt (const char* switchId, juce::StringArray names) const { auto d = *this; d.altId = switchId; d.altNames = std::move (names); return d; }
};

namespace P
{
    inline ParamDef lin (const char* id, const char* name, float mn, float mx, float df, const char* unit = "")
    { ParamDef d; d.id = id; d.name = name; d.min = mn; d.max = mx; d.def = df; d.unit = unit; return d; }

    inline ParamDef log (const char* id, const char* name, float mn, float mx, float df, const char* unit = "")
    { auto d = lin (id, name, mn, mx, df, unit); d.scale = Scale::log; return d; }

    inline ParamDef pct (const char* id, const char* name, float df)  { return lin (id, name, 0, 1, df, "%"); }
    inline ParamDef bip (const char* id, const char* name, float df)  { return lin (id, name, -1, 1, df, "%"); }

    inline ParamDef choice (const char* id, const char* name, juce::StringArray c, int df)
    { auto d = lin (id, name, 0, (float) (c.size() - 1), (float) df); d.scale = Scale::choice; d.choices = std::move (c); return d; }

    inline ParamDef toggle (const char* id, const char* name, bool df)
    { auto d = lin (id, name, 0, 1, df ? 1.0f : 0.0f); d.scale = Scale::toggle; return d; }

    inline ParamDef div (const char* id, const char* name, int df) { return choice (id, name, SyncDiv::names(), df); }
}

//==============================================================================
struct Param : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Param>;

    explicit Param (ParamDef d) : def (std::move (d))
    {
        const float n = def.toNorm (def.def);
        base.store (n); live.store (n); eff = n;
    }

    const ParamDef def;
    std::atomic<float> base { 0 };   // the value the user set (0..1)
    std::atomic<float> live { 0 };   // the value shown in the UI, modulation included
    std::atomic<bool>  exposed { true };

    std::function<void (float)> onBaseChanged;   // message thread
    std::function<void (bool)>  onGesture;
    std::function<void()>       onUserToggle;      // just before the user flips the switch

    // If bound to a free "Host Param": which slot, and how to notify FL (message thread)
    std::atomic<int> hostSlot { -1 };
    std::function<void (float)> onHost;
    std::function<void (bool)>  onHostGesture;

    void gesture (bool begin) { if (onGesture) onGesture (begin); if (onHostGesture) onHostGesture (begin); }
    void setByUser (float n)  { gesture (true); setBase (n); gesture (false); }

    // Audio thread only
    juce::SmoothedValue<float> sv; float eff = 0;      // sv: base + modulation, smoothed over 5 ms

    float value() const { return def.toValue (eff); }
    void setBase (float n) { n = juce::jlimit (0.0f, 1.0f, n); if (juce::exactlyEqual (live.load(), base.load())) live.store (n); /* the UI should see the new value even while audio is stopped */ base.store (n); if (onBaseChanged) onBaseChanged (n); if (onHost) onHost (n); }
    void setValue (float v) { setBase (def.toNorm (v)); }
    float defaultNorm() const { return def.defaultFn ? def.defaultFn() : def.toNorm (def.def); }
};

// on/off state bound to an FL parameter (lane mute / bypass)
struct Flag
{
    explicit Flag (bool b) : v (b) {}
    std::atomic<bool> v; std::function<void (bool)> changed, onGesture;
    operator bool() const { return v.load (std::memory_order_relaxed); }
    bool load() const     { return v.load (std::memory_order_relaxed); }
    bool operator= (bool b) { v.store (b); if (changed) changed (b); return b; }
    void setByUser (bool b) { if (onGesture) onGesture (true); *this = b; if (onGesture) onGesture (false); }
};

struct Node : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Node>;

    int id = 0;
    juce::String type, name;
    juce::ReferenceCountedArray<Param> params;
    std::atomic<bool> snapParams { true };       // skip smoothing in the next block

    int add (ParamDef d) { params.add (new Param (std::move (d))); return params.size() - 1; }

    int indexOf (const juce::String& pid) const
    {
        for (int i = 0; i < params.size(); ++i) if (params.getObjectPointerUnchecked (i)->def.id == pid) return i;
        return -1;
    }
    Param* find (const juce::String& pid) const { const int i = indexOf (pid); return i < 0 ? nullptr : params.getObjectPointerUnchecked (i); }

    float v (int i) const { return params.getObjectPointerUnchecked (i)->value(); }
    bool  on (int i) const { return params.getObjectPointerUnchecked (i)->eff >= 0.5f; }
    int   ch (int i) const { return (int) v (i); }
};

//==============================================================================
struct ChunkInfo
{
    double sampleRate = 44100, bpm = 120, ppq = 0;
    bool playing = false, offline = false;      // offline: FL is rendering
    const float* sideL = nullptr;      // nullptr without a sidechain
    const float* sideR = nullptr;
    int offset = 0;                    // position inside the internal block
    const juce::MidiBuffer* midi = nullptr;   // for the whole internal block
    const juce::AudioPlayHead::PositionInfo* position = nullptr;

    double samplesPerBeat() const { return sampleRate * 60.0 / juce::jmax (1.0, bpm); }
};

struct DelayComp
{
    std::vector<float> l, r; int w = 0, len = 0;
    void setLength (int n) { len = n; l.assign ((size_t) n, 0.0f); r.assign ((size_t) n, 0.0f); w = 0; }
    void reset() { std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f); }
    void process (float* a, float* b, int n)
    {
        if (len <= 0) return;
        for (int i = 0; i < n; ++i)
        {
            std::swap (a[i], l[(size_t) w]);
            std::swap (b[i], r[(size_t) w]);
            if (++w >= len) w = 0;
        }
    }
};

// Measures the step caused by a sudden choice or structure change and fades it out over a few ms
struct Declick
{
    float y1[2] {}, y2[2] {}, off[2] {}; bool armed = false;
    void reset() { *this = Declick(); }
    void process (float* l, float* r, int n, float decay)
    {
        float* ch[2] { l, r };
        for (int c = 0; c < 2; ++c)
        {
            float* b = ch[c]; if (armed) { const float slope = y1[c] - y2[c], j = y1[c] + slope - b[0]; if (std::abs (j) > 0.004f + 2 * std::abs (slope)) off[c] = juce::jlimit (-2.0f, 2.0f, j); }
            if (std::abs (off[c]) > 1.0e-6f) for (int i = 0; i < n; ++i) { b[i] += off[c]; off[c] *= decay; } else off[c] = 0;
            y2[c] = n > 1 ? b[n - 2] : y1[c]; y1[c] = b[n - 1];
        }
        armed = false;
    }
};

// All the memory of a setting that changes the latency or the signal path (e.g. Linear Phase in Pro EQ). Built on the message thread, reaches the audio thread together with the graph
struct ModuleConfig : juce::ReferenceCountedObject { using Ptr = juce::ReferenceCountedObjectPtr<ModuleConfig>; };

struct LiveTap;
struct Module : Node
{
    using Ptr = juce::ReferenceCountedObjectPtr<Module>;

    // Delta listening: output - clean sound. Not saved with the project, so a forgotten Delta does not survive a reload.
    // reference: the clean sound the output would equal if the effect were neutral. dl/dr arrive latency-aligned; effects that carry
    // filters inside (oversampling, DC filter, band splitter) build their own counterpart from l/r, i.e. from the input
    std::atomic<bool> delta { false }; float deltaFade = 0;
    virtual float dcHz() const { return 0; }                      // corner of the DC filter, for effects that run the sound through one: the generic Delta sends the clean sound through the same filter
    virtual void clearReference() {}
    virtual void reference (const float* /*l*/, const float* /*r*/, float* /*dl*/, float* /*dr*/, int, const ChunkInfo&) {}
    virtual LiveTap* live() { return nullptr; }                   // effects with a scrolling graph

    std::atomic<bool> bypass { false };
    bool collapsed = false;

    virtual void prepare (double sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process (float* l, float* r, int n, const ChunkInfo&) = 0;
    virtual int  latency() const { return 0; }
    virtual bool isHosted() const { return false; }
    virtual bool canHearSide() const { return false; }           // may read the sidechain input: the rack hands it the signal with the delay of its position
    virtual bool softCeiling() const { return true; }            // its output stops softly at +12 dBFS (4.0); below 3.0 the sound is untouched
    virtual bool dcFree() const { return false; }                 // its output is peak-limited and free of DC: no DC blocker runs after it
    virtual bool addsDc() const { return true; }                  // false: linear, creates no DC but passes incoming DC on; the effect before it decides
    virtual void saveExtra (juce::ValueTree&) const {}           // state that is not a parameter (e.g. a sample file)
    virtual void loadExtra (const juce::ValueTree&) {}
    virtual void sweep() {}                                       // message thread, 10 times a second: frees the large memory the audio thread let go of (e.g. an old sound file)
    std::atomic<float> phaseUi { -1 };                            // playing position of step-based effects, 0..1

    // Every value other than 0 asks for its own settings object. When it changes, the rack rebuilds the graph and fades the sound around the switch
    virtual int  config() const { return 0; }                     // message thread
    virtual ModuleConfig::Ptr makeConfig (double /*sampleRate*/) { return nullptr; }
    virtual void adopt (ModuleConfig*) {}                         // audio thread: a new graph took over
    virtual int  warmUp() const { return 0; }                     // audio thread: time until an empty line is filled (samples)
    ModuleConfig::Ptr cfg; int cfgKey = 0;                        // message thread
    bool syncConfig (double sampleRate) { const int k = config(); if (k == cfgKey) return false; cfg = k != 0 ? makeConfig (sampleRate) : nullptr; cfgKey = k; return true; }
    void dropConfig() { cfg = nullptr; cfgKey = 0; }

    // Live (low latency) mode. The rack sets lowLatency before it builds the graph; the settings of the user stay as they are
    std::atomic<bool> lowLatency { false };
    virtual bool swappedInLive() const { return false; }          // its current setting costs more than 2 ms, so Live plays something faster instead
    virtual bool bypassedInLive() const { return false; }         // it has no faster form: Live passes the sound by it
    bool liveNow() const { return lowLatency.load (std::memory_order_relaxed) && swappedInLive(); }      // for the LIVE mark on the card

    // The audio thread's bypass fade.  rested: a module with a settings object has not run for a while; warm: the clean sound carries on until its line is filled
    float wetFade = 1.0f; Declick declick; bool rested = false; int warm = 0; float ceilDc[2] {};
};

//==============================================================================
struct ModContext
{
    double sampleRate = 44100, bpm = 120, ppq = 0;
    bool playing = false, noteOn = false, hasSide = false;
    int n = kChunk, heldNotes = 0;
    float inPeak = 0, sidePeak = 0, note = 60, velocity = 0, modWheel = 0, pitchBend = 0;
    const float *inL = nullptr, *inR = nullptr, *sideL = nullptr, *sideR = nullptr;      // the signal for these n samples; empty without a sidechain
};

class Mseg;
struct Modulator : Node
{
    using Ptr = juce::ReferenceCountedObjectPtr<Modulator>;
    virtual void saveExtra (juce::ValueTree&) const {}            // state that is not a parameter (e.g. MSEG points)
    virtual void loadExtra (const juce::ValueTree&) {}
    virtual Mseg* mseg() { return nullptr; }
    std::atomic<float> out { 0 }, phaseUi { 0 };
    std::atomic<bool>  connected { false };           // skipped in the audio loop when it has no target
    float cur = 0;                                   // audio thread
    virtual float tick (const ModContext&) = 0;
    virtual void reset() {}
    virtual void prepare (double /*sampleRate*/) { reset(); }      // while audio is stopped or the object is not in the graph yet

    virtual bool tracksPitch() const { return false; }             // drives frequency targets as a note (PitchLink)
    float note = 48, gain = 1;                       // audio thread: current note and depth
    std::atomic<float> noteUi { 48 };
    std::atomic<int> watch { 0 };                    // refilled by the UI while the card is open: keep running for this many samples even without a target
    virtual float shapeAt (float /*phase*/) const { return 0; }   // for drawing in the UI
};

struct Connection : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Connection>;
    int source = 0, target = 0;
    juce::String param;
    std::atomic<float> amount { 0 };
};
