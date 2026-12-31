#pragma once
#include "Core.h"
#include "Dsp.h"
#include "Effects.h"
#include "Modulators.h"
#include "HostedModule.h"
#include "LinearPhase.h"
#include "OutputGuard.h"
#include "LiveTap.h"
#include "Loudness.h"
#include <map>

struct Lane : Node
{
    using Ptr = juce::ReferenceCountedObjectPtr<Lane>;
    enum { gain, pan, mix };
    Lane (int index)
    {
        id = kLaneIdBase + index; type = "lane"; name = juce::String (index + 1);
        add (P::lin ("gain", "Gain", -60, 12, 0, "dB")); add (P::bip ("pan", "Pan", 0)); add (P::pct ("mix", "Mix", 1));
    }
    Flag on { true }, mute { false }; std::atomic<bool> solo { false };
    std::atomic<bool> link { false };                 // parallel with the next lane
    juce::ReferenceCountedArray<Module> modules;      // message thread
    std::atomic<float> peak { 0 };
    dsp::Ramp gl, gr, mx; float active = 1, pass = 1, open = 1; dsp::Shield shield;   // audio thread: running, passes while disabled, not muted (each a 0..1 fade)
};

//==============================================================================
// The model lives on the message thread; the audio thread works on an immutable Graph copy that is rebuilt
// on every change (it waits for no lock and allocates no memory).
class Rack : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    Rack();
    ~Rack() override;

    // --- audio ---
    void prepare (double sampleRate);
    void process (float* l, float* r, int n, const float* sideL, const float* sideR, const juce::MidiBuffer&, const juce::AudioPlayHead::PositionInfo*, int hostOffset = 0);      // hostOffset: place of this part within the host block (for MIDI and ppq)
    // Switched off by the host: the clean sound with exactly the latency of the rack, so nothing moves in time. The effects fade out within 8 ms, then they rest; the arguments after n are for that fade only
    void processBypassed (float* l, float* r, int n, const float* sideL, const float* sideR, const juce::MidiBuffer&, const juce::AudioPlayHead::PositionInfo*, int hostOffset = 0);
    int  getLatency() const { return latency; }        // reported to FL: path + master protection
    double tailSeconds() const { return tailSec.load (std::memory_order_relaxed); }      // how long the rack may sound after its input has ended
    void setNonRealtime (bool);
    // Live: engines that add more than 2 ms are replaced by ones without latency while playing. Not part of a patch, no undo step.
    // A render always uses the full engines: it leaves Live before its first sample
    void setLive (bool); bool isLive() const { return live; } bool playsLive() const { return liveBuilt; }
    std::function<void (int)> onLatencyChanged;
    std::function<void()> onEdited;

    // --- model ---
    Lane&  lane (int i) const { return *lanes.getObjectPointerUnchecked (i); }
    const juce::ReferenceCountedArray<Modulator>& getModulators() const { return mods; }
    const juce::ReferenceCountedArray<Connection>& getConnections() const { return conns; }
    Node::Ptr macros, master, split;                   // master: mix, out; split: crossover frequencies
    void setBands (int);                               // 0: Lanes; kMidSide: the first two lanes are Mid and Side; 3 or 4: the first lanes become bands. The rest run after the sum
    int  getBands() const { return bands; }
    void setLinearSplit (bool); bool linearSplit() const { return linSplit; }      // crossover: Min Phase (LR4, no latency) or Lin Phase (FIR, with PDC)
    void setSideAligned (bool); bool sideAligned() const { return sideAlign; }      // sidechain aligned to the module's latency inside the rack. Opens switched off in projects older than 2.2 that listen to a sidechain
    double rate() const { return sampleRate; }
    int  protection() const { auto* p = master->params[2].get(); return (int) p->def.toValue (p->base.load (std::memory_order_relaxed)); }      // OutputGuard::Mode
    float protectionDb() const { return guard != nullptr ? guard->reduction.load() : 0.0f; }
    bool laneUsed (int) const;                         // a lane that has an effect, a setting or a connection
    int  usedLanes() const;                            // number of lanes up to the last used one
    int  visibleLanes() const { return juce::jlimit (1, kNumLanes, juce::jmax (shownLanes, bands, usedLanes())); }
    int  shownLanes = 3;                               // number of lanes open in the UI; saved with the project
    static bool isDynamic (int nodeId) { return nodeId >= kFirstDynamicId || nodeId == kSplitId; }
    juce::String macroNames[kNumMacros], presetName;

    Module::Ptr    addInternal (int laneIndex, int position, const juce::String& type);
    Module::Ptr    addHosted (int laneIndex, int position, const juce::PluginDescription&, juce::String& error);
    void           removeModule (int id);
    void           moveModule (int id, int laneIndex, int position);
    Module::Ptr    duplicateModule (int id, int laneIndex, int position);
    bool           findModule (int id, int& laneIndex, int& position) const;
    void           retryHosted (int id);               // try again after a crash or a missing file

    Modulator::Ptr addModulator (const juce::String& type);
    void           removeModulator (int id);

    Connection::Ptr connect (int source, int target, const juce::String& param, float amount);
    Connection::Ptr link (int source, Node& target, Param&);      // new connection from the UI: 30%; one-to-one tracking when a Pitch Tracker is bound to a frequency
    float modulation (const Connection&, const ParamDef&) const;  // UI: the value the connection adds to its target at the moment (on the 0..1 scale)
    Connection::Ptr findConnection (int source, int target, const juce::String& param) const;
    void            disconnect (const Connection*);
    Node*           findNode (int id) const;
    juce::String    sourceName (int id) const;

    // --- Host Param 1-16: opens effect/modulator knobs to FL automation ---
    int  assignHostSlot (int nodeId, const juce::String& param);   // returns a free slot, or -1
    void clearHostSlot (int slot);
    bool hasFreeHostSlot() const;
    juce::String hostSlotLabel (int slot) const;       // "Pro-Q 4 Freq" or empty; from any thread
    void applyHostSlotsIdle();                         // knobs show automation even while audio is not running (message thread)
    std::atomic<float> hostValue[kNumHostSlots] {};
    std::function<void (int, float)> onHostValue;      // knob -> FL
    std::function<void (int, bool)>  onHostGesture;
    std::function<void()> onHostSlotsChanged;

    void clear();                                      // empty rack
    void changed();                                    // structural change: rebuild the graph + notify the UI

    // --- state and undo ---
    juce::ValueTree toTree (bool allowCachedPluginState);
    void fromTree (const juce::ValueTree&);
    void loadSmooth (const juce::ValueTree&, std::function<void()> done = {});      // patch change: the new modules are prepared first, then the sound fades down briefly and the rack is swapped
    void flushSwitch();                                // apply the pending change at once
    bool isSwitching() const { return pending != nullptr; }
    void commit();                                     // create an undo step
    void undo(); void redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }
    void resetHistory();

    // --- A | B: each side has its own rack and its own undo history. When first opened B is a copy of A ---
    int  activeSlot() const { return pendingSlot >= 0 ? pendingSlot : ab; }
    void switchSlot (int);                             // the output fades down briefly, the rack changes, and it opens up once the new path has warmed up
    void copySlot();                                   // the open one -> the other
    bool otherSlotUsed() const { return slots[1 - ab].state.isValid(); }
    void slotsToTree (juce::ValueTree&) const;         // for the FL project only; .rafpatch is a single rack
    void slotsFromTree (const juce::ValueTree&);

    static int  macroSourceId (int i) { return kMacroIdBase + i; }
    std::atomic<float> macroOut[kNumMacros] {};
    std::atomic<float> inPeak { 0 }, outPeak { 0 }; std::atomic<float> rawPeak { 0 }; std::atomic<int> repairs { 0 };      // the last two are for the tests: peak of the modules before the guard, number of NaN/Inf samples cleaned
    std::atomic<bool> delta { false };                 // Delta at the main output: output - latency-aligned input. Not saved
    LiveTap guardTap; ScopeTap scope;                  // filled as long as the UI asks for it

    // --- Match: sets Output once so that the output sounds as loud as the input (message thread) ---
    void startMatch(); void cancelMatch() { match.cancel(); } bool isMatching() const { return match.state.load() == LoudnessMatch::listening; }
    struct MatchNote { int serial = 0; bool ok = false, limited = false; float db = 0; }; MatchNote matchNote;      // result of the last measurement; serial goes up with each result. limited: the needed gain did not fit Output's range
    juce::CriticalSection modelLock;
    juce::SharedResourcePointer<PluginHost> pluginHost;      // keep the plugin list in memory as long as a rack lives

private:
    struct DelayNode : juce::ReferenceCountedObject { using Ptr = juce::ReferenceCountedObjectPtr<DelayNode>; DelayComp d; };
    // The recent past of the sidechain: each module reads as far back as the latency of the sound that reaches it
    struct SideRing : juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<SideRing>; std::vector<float> l, r; int mask = 0, at = 0, quiet = 0; explicit SideRing (int size) : l ((size_t) size), r ((size_t) size), mask (size - 1), quiet (size) {}
        void push (const float* a, const float* b, int n)
        {
            if (a != nullptr) quiet = 0; else if (quiet > mask) return; else quiet += n;
            for (int i = 0; i < n; ++i) { const auto k = (size_t) ((at + i) & mask); l[k] = a != nullptr ? a[i] : 0.0f; r[k] = b != nullptr ? b[i] : 0.0f; } at = (at + n) & mask;
        }
        void read (float* a, float* b, int n, int back) const { for (int i = 0; i < n; ++i) { const auto k = (size_t) ((at - n - back + i) & mask); a[i] = l[k]; b[i] = r[k]; } }
    };
    struct GraphConn { Connection::Ptr c; int src, param; bool pitch = false; float scale = 1, offset = 0; };      // pitch: target is a frequency, source is a note (PitchLink)
    struct HostBind { Node::Ptr keep; int slot, param; Param *a, *b, *mode; HostedModule* hosted; };      // b: the other one of the pair, mode: the Sync switch that says which one is valid
    struct GraphNode { Node::Ptr node; std::vector<GraphConn> conns; };
    struct GraphModule : GraphNode { Module* m = nullptr; HostedModule* hosted = nullptr; DelayNode::Ptr dly; ModuleConfig::Ptr cfg; int sideAt = 0; bool skip = false; bool off() const { return m->bypass || skip; } };      // sideAt: latency of its input relative to the sidechain; skip: Live passes the sound by it
    struct GraphLane : GraphNode { Lane* lane = nullptr; std::vector<GraphModule> modules; DelayNode::Ptr dry, align; bool link = false, mono = false; };       // mono: a Mid or Side lane, both channels carry a single signal
    struct GraphMod : GraphNode { Modulator* m = nullptr; bool used = false; };
    struct Graph : juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<Graph>;
        GraphLane lanes[kNumLanes]; std::vector<GraphMod> mods; std::vector<int> order; std::vector<HostBind> binds; GraphNode master, macros, split; DelayNode::Ptr masterDry, pad, msDry; SideRing::Ptr side, past; LinCrossover::Ptr lin; OutputGuard::Ptr guard; int latency = 0, bands = 0; int fullLatency() const { return latency + (guard != nullptr ? guard->latency : 0); } juce::uint64 layout = 0;      // latency: the path before the protection; layout: number of bands, parallel links, phase modes and protection
    };

    void timerCallback() override;
    LoudnessMatch match; float matchFrom = 0; juce::uint32 matchStart = 0; void finishMatch();
    void rebuild();
    void collectGarbage();
    GraphNode makeNode (Node*) const;
    DelayNode::Ptr getDelay (int key, int length);
    void bindHostSlots(); void buildGraph (bool rendering = false); std::atomic<bool> latencyOwed { false }; bool configStale() const; void take(); int guardLatency() const { return guard != nullptr ? guard->latency : 0; } LinCrossover::Ptr linXover; OutputGuard::Ptr guard; SideRing::Ptr sideRing; bool linSplit = false, sideAlign = true, modOrder = true;      // modOrder: source first, then target. It was list order before 2.3
    void orderMods (Graph&) const;
    int newId() { return nextId++; }
    struct HostSlot { int node = 0; juce::String param, label; Param::Ptr bound; }; HostSlot hostSlots[kNumHostSlots]; float hostSeen[kNumHostSlots] {}, idleSeen[kNumHostSlots] {}; juce::String shownNames;
    Param* slotTarget (int slot, Node&) const; static bool twinActive (const Param& a, const Param* mode) { return mode != nullptr && ! a.def.condMet ((int) mode->def.toValue (mode->base.load (std::memory_order_relaxed))); }
    static void drive (const HostBind&, float);
    struct Slot { juce::ValueTree state, last; std::vector<juce::ValueTree> undo, redo; }; Slot slots[2]; int ab = 0, pendingSlot = -1; bool parking = false; std::map<int, Module::Ptr> parked;      // parked: modules that exist only on the closed side; plugins are not reloaded on every switch
    Module::Ptr unpark (const juce::ValueTree&, int id); void prune(); void preload (const juce::ValueTree&); void applySlot (int, const juce::ValueTree& before);
    juce::ValueTree moduleToTree (Module&, bool allowCached);
    Module::Ptr moduleFromTree (const juce::ValueTree&, int id);
    struct Prepared { juce::ValueTree tree; std::vector<std::vector<Module::Ptr>> lanes; std::vector<juce::ValueTree> laneTrees; std::map<int, Modulator::Ptr> mods; int maxId = 0; bool fresh = false; };
    Prepared prepareTree (const juce::ValueTree&, bool reuse); void commitTree (Prepared&); void replaceWith (const juce::ValueTree&); void switchTo (std::function<void()>); void restoreStep (const juce::ValueTree&);
    static void paramsToTree (const Node&, juce::ValueTree&);
    static void paramsFromTree (Node&, const juce::ValueTree&);

    static float pitched (const GraphConn& k, const float* src) { return k.c->amount.load (std::memory_order_relaxed) * src[k.src + 2 * kMaxSources] * (k.offset + k.scale * src[k.src + kMaxSources]); }
    bool apply (GraphNode&, const float* sources, int n);      // true: a choice or a switch changed
    void processSegment (Graph&, float* l, float* r, int n, const float* sl, const float* sr, const juce::MidiBuffer&, const juce::AudioPlayHead::PositionInfo*, int hostOffset);
    void processMidSide (Graph&, float* l, float* r, int n, bool anySolo, const ChunkInfo&);
    void processLane (Graph&, GraphLane&, float* l, float* r, int n, bool passWhenOff, bool active, ChunkInfo);
    void processModule (Graph&, GraphModule&, float* l, float* r, int n, ChunkInfo); void keepTime (GraphModule&, float* a, float* b, int n, bool aligned);

    juce::ReferenceCountedArray<Lane> lanes; juce::ReferenceCountedArray<Modulator> mods; juce::ReferenceCountedArray<Connection> conns;
    int nextId = kFirstDynamicId, latency = 0, bands = 0; double sampleRate = 44100;

    // Host bypass. pastInput: what came in lately, long enough for the latency. bypassed: 1 while the host has Raf switched off; on the way back it falls to 0 once the lines of the path have filled up again
    SideRing::Ptr pastInput; float bypassed = 0; int bypassHold = 0; bool leaving = false; std::atomic<double> tailSec { 0.0 }; void crossToClean (float* l, float* r, int n);

    juce::SpinLock graphLock; Graph::Ptr current, audioGraph; Graph* toldGraph = nullptr; bool toldOffline = false; std::vector<Graph::Ptr> retired; std::map<int, DelayNode::Ptr> delays;

    // audio thread
    float modVals[kMaxChunks][kSourceSlots] {}, lastMods[kSourceSlots] {};
    std::vector<float> bandBuf; dsp::Crossover xover; dsp::Shield shield; Declick declick; int lastBands = 0; static constexpr int kHist = 16384; std::vector<float> histL, histR; int histPos = 0, modeHold = 0, modeLat = 0; float fadeStep = 0.0026f, modeFade = 1, modeGain = 1, modeStep = 0.001f, cut = 1, feed = 1; int cutHold = 0, modeDrain = 0; bool modeOut = false, bridge = true, guardSwap = false; std::atomic<bool> muteReq { false }, muted { false }; std::atomic<juce::uint32> lastProcess { 0 };      // Lanes <-> Multiband and parallel/serial switches go through the clean sound
    bool wetAny = false, tailClean = false;      // is any effect running in this block, and is the last one a limiter
    float dcCoef = 0.0007f, clickDecay = 0.99f; std::vector<float> laneL, laneR, dryL, dryR, modL, modR, inL, inR, sumL, sumR, mDryL, mDryR, sideL, sideR, refL, refR; dsp::Shield refShield; dsp::OnePole refDc[8][2]; float deltaFade = 0;
    juce::MidiBuffer segMidi; ModContext mc; double freePpq = 0; bool noteHeld[128] {};

    std::vector<juce::ValueTree> undoStack, redoStack; juce::ValueTree lastState; bool restoring = false; std::atomic<bool> nonRealtime { false }, live { false }, liveBuilt { false }; bool wantsLive() const { return live && ! nonRealtime; } void leaveLive(); std::function<void()> pending; juce::uint32 switchStart = 0;
};
