#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
// FL's counterpart of a knob in the rack: values are 0..1, text is in the knob's own unit
struct LinkedParam : juce::AudioParameterFloat
{
    LinkedParam (const juce::String& pid, const juce::String& nm, const ParamDef& d)
        : AudioParameterFloat (juce::ParameterID { pid, 1 }, nm, juce::NormalisableRange<float> (0.0f, 1.0f), d.toNorm (d.def),
                               juce::AudioParameterFloatAttributes().withStringFromValueFunction ([d] (float v, int) { return d.text (v); }).withValueFromStringFunction ([d] (const juce::String& s) { return d.parse (s); })) {}
};

// The name a Macro has in the rack also shows in FL's automation list
struct MacroParam : LinkedParam
{
    Rack& rack; int index;
    MacroParam (Rack& r, int i) : LinkedParam ("macro" + juce::String (i + 1), "Macro " + juce::String (i + 1), r.macros->params[i]->def), rack (r), index (i) {}
    juce::String getName (int len) const override { const juce::ScopedLock sl (rack.modelLock); return rack.macroNames[index].substring (0, len); }
};

// A free parameter carries the name of the knob it is bound to in Raf
struct HostSlotParam : juce::AudioParameterFloat
{
    Rack& rack; int index;
    HostSlotParam (Rack& r, int i) : AudioParameterFloat (juce::ParameterID { "host" + juce::String (i + 1), 1 }, "Host Param " + juce::String (i + 1), juce::NormalisableRange<float> (0.0f, 1.0f), 0.0f), rack (r), index (i) {}
    juce::String getName (int len) const override { const auto l = rack.hostSlotLabel (index); return (l.isEmpty() ? "Host Param " + juce::String (index + 1) : "H" + juce::String (index + 1) + " " + l).substring (0, len); }
};
}

juce::AudioProcessorValueTreeState::ParameterLayout RafProcessor::makeLayout()
{
    // The ids must not change: automation in FL projects depends on them
    juce::AudioProcessorValueTreeState::ParameterLayout l; for (int i = 0; i < kNumMacros; ++i) l.add (std::make_unique<MacroParam> (rack, i));
    l.add (std::make_unique<LinkedParam> ("mix", "Dry/Wet", rack.master->params[0]->def)); l.add (std::make_unique<LinkedParam> ("out", "Output", rack.master->params[1]->def));
    for (int i = 0; i < kNumLanes; ++i)
    {
        const juce::String id = "lane" + juce::String (i + 1) + "_", nm = "Lane " + juce::String (i + 1) + " "; for (auto* p : rack.lane (i).params) l.add (std::make_unique<LinkedParam> (id + p->def.id, nm + p->def.name, p->def));
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id + "mute", 1 }, nm + "Mute", false)); l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id + "bypass", 1 }, nm + "Bypass", false));
    }
    for (int i = 0; i < kNumHostSlots; ++i) l.add (std::make_unique<HostSlotParam> (rack, i));
    return l;
}

RafProcessor::RafProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withInput ("Sidechain", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", makeLayout())
{
    auto send = [] (juce::AudioProcessorParameter* hp, float v) { if (! juce::exactlyEqual (hp->getValue(), v)) hp->setValueNotifyingHost (v); };
    auto gesture = [] (juce::AudioProcessorParameter* hp) { return [hp] (bool begin) { if (begin) hp->beginChangeGesture(); else hp->endChangeGesture(); }; };
    auto link = [&] (const juce::String& id, Param* p) { auto* hp = apvts.getParameter (id); jassert (hp != nullptr); links.push_back ({ hp, p }); p->onBaseChanged = [hp, send] (float v) { send (hp, v); }; p->onGesture = gesture (hp); };
    auto linkFlag = [&] (const juce::String& id, Flag& f, bool inv) { auto* hp = apvts.getParameter (id); jassert (hp != nullptr); flags.push_back ({ hp, &f, inv }); f.changed = [hp, inv, send] (bool b) { send (hp, b != inv ? 1.0f : 0.0f); }; f.onGesture = gesture (hp); };
    for (int i = 0; i < kNumMacros; ++i) link ("macro" + juce::String (i + 1), rack.macros->params[i].get());
    link ("mix", rack.master->params[0].get()); link ("out", rack.master->params[1].get());
    for (int i = 0; i < kNumLanes; ++i) { auto& l = rack.lane (i); const juce::String id = "lane" + juce::String (i + 1) + "_"; for (auto* p : l.params) link (id + p->def.id, p); linkFlag (id + "mute", l.mute, false); linkFlag (id + "bypass", l.on, true); }
    for (int i = 0; i < kNumHostSlots; ++i) hostParams[i] = apvts.getParameter ("host" + juce::String (i + 1));

    rack.onHostValue = [this, send] (int s, float v) { send (hostParams[s], v); };
    rack.onHostGesture = [this] (int s, bool begin) { if (begin) hostParams[s]->beginChangeGesture(); else hostParams[s]->endChangeGesture(); };
    rack.onHostSlotsChanged = [this] { macroRenamed(); };
    rack.onLatencyChanged = [this] (int l) { setLatencySamples (l); };
    rack.onEdited = [this] { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); };
}

RafProcessor::~RafProcessor() { *alive = false; rack.onLatencyChanged = nullptr; rack.onEdited = nullptr; rack.onHostValue = nullptr; rack.onHostGesture = nullptr; rack.onHostSlotsChanged = nullptr; }

void RafProcessor::macroRenamed() { updateHostDisplay (ChangeDetails().withParameterInfoChanged (true)); }

void RafProcessor::pullHostParameters()
{
    for (auto& [hp, p] : links) p->base.store (hp->getValue(), std::memory_order_relaxed);
    for (auto& f : flags) f.flag->v.store ((f.hp->getValue() >= 0.5f) != f.inverted, std::memory_order_relaxed);
    for (int i = 0; i < kNumHostSlots; ++i) rack.hostValue[i].store (hostParams[i]->getValue(), std::memory_order_relaxed);
}

juce::AudioProcessorParameter* RafProcessor::hostParameterFor (const Param& p) const { for (auto& [hp, q] : links) if (q == &p) return hp; const int s = p.hostSlot; return s >= 0 ? hostParams[s] : nullptr; }
void RafProcessor::touch (juce::AudioProcessorParameter& p) { p.beginChangeGesture(); p.setValueNotifyingHost (p.getValue()); p.endChangeGesture(); }

void RafProcessor::prepareToPlay (double sr, int block)
{
    monoR.assign ((size_t) juce::jmax (block, 64), 0.0f); pullHostParameters(); rack.setNonRealtime (isNonRealtime()); rack.prepare (sr); setLatencySamples (rack.getLatency());
}

bool RafProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet(); const auto st = juce::AudioChannelSet::stereo(), mo = juce::AudioChannelSet::mono();
    if (in != out || (in != st && in != mo)) return false;
    if (l.inputBuses.size() > 1) { const auto& s = l.inputBuses.getReference (1); if (! s.isDisabled() && s != st && s != mo) return false; }
    return true;
}

void RafProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { through (buffer, midi, false); }
void RafProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) { through (buffer, midi, true); midi.clear(); }

void RafProcessor::through (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool bypass)
{
    juce::ScopedNoDenormals nd; const int n = buffer.getNumSamples(); if (n == 0) return; pullHostParameters();
    auto main = getBusBuffer (buffer, true, 0); if (main.getNumChannels() == 0) return;
    const float *sl = nullptr, *sr = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled()) { auto side = getBusBuffer (buffer, true, 1); if (side.getNumChannels() > 0) { sl = side.getReadPointer (0); sr = side.getReadPointer (juce::jmin (1, side.getNumChannels() - 1)); } }
    juce::Optional<juce::AudioPlayHead::PositionInfo> pos; if (auto* ph = getPlayHead()) pos = ph->getPosition(); const auto* pi = pos ? &*pos : nullptr;

    auto play = [&] (float* l, float* r, int len, const float* a, const float* b, int offset) { if (bypass) rack.processBypassed (l, r, len, a, b, midi, pi, offset); else rack.process (l, r, len, a, b, midi, pi, offset); };
    if (main.getNumChannels() >= 2) play (main.getWritePointer (0), main.getWritePointer (1), n, sl, sr, 0);
    else for (int o = 0; o < n && ! monoR.empty();)      // if the host sends a larger block than announced it is processed in parts
    {
        const int k = juce::jmin ((int) monoR.size(), n - o); float* l = main.getWritePointer (0, o); std::copy (l, l + k, monoR.begin()); play (l, monoR.data(), k, sl != nullptr ? sl + o : nullptr, sr != nullptr ? sr + o : nullptr, o);
        for (int i = 0; i < k; ++i) l[i] = 0.5f * (l[i] + monoR[(size_t) i]); o += k;
    }
    midi.clear();
}


//==============================================================================
void RafProcessor::getStateInformation (juce::MemoryBlock& mb)
{
    juce::ValueTree t; { const juce::ScopedLock sl (pendingLock); if (pendingState.isValid()) t = pendingState.createCopy(); }
    // Loaded VST3s hand over their state on the message thread; take it BEFORE the model lock to avoid a deadlock
    std::unique_ptr<juce::MessageManagerLock> mml; if (! juce::MessageManager::existsAndIsCurrentThread()) mml = std::make_unique<juce::MessageManagerLock>();
    if (! t.isValid()) { rack.flushSwitch(); pullHostParameters(); rack.applyHostSlotsIdle(); t = rack.toTree (false); rack.slotsToTree (t); t.setProperty ("patchB", otherPatchKey, nullptr); t.setProperty ("uiW", uiWidth, nullptr); t.setProperty ("uiH", uiHeight, nullptr); t.setProperty ("uiCompact", uiCompact, nullptr); t.setProperty ("uiCW", uiCompactW, nullptr); t.setProperty ("uiCH", uiCompactH, nullptr); t.setProperty ("uiLane", uiLane, nullptr); t.setProperty ("live", rack.isLive(), nullptr); t.setProperty ("uiPad", showPad, nullptr); t.setProperty ("uiScope", showScope, nullptr); t.setProperty ("uiScopeMode", scopeMode, nullptr); t.setProperty ("uiPadX", padX, nullptr); t.setProperty ("uiPadY", padY, nullptr); t.setProperty ("patch", patchKey, nullptr); }
    if (auto x = t.createXml()) copyXmlToBinary (*x, mb);
}

void RafProcessor::applyState (const juce::ValueTree& t)
{
    uiWidth = juce::jlimit (1080, 2600, (int) t.getProperty ("uiW", 1240)); uiHeight = juce::jlimit (640, 1600, (int) t.getProperty ("uiH", 800)); uiCompact = (bool) t.getProperty ("uiCompact", false); uiCompactW = juce::jlimit (980, 2600, (int) t.getProperty ("uiCW", 1200)); uiCompactH = juce::jlimit (330, 560, (int) t.getProperty ("uiCH", 360)); uiLane = juce::jlimit (0, kNumLanes - 1, (int) t.getProperty ("uiLane", 0)); showPad = (bool) t.getProperty ("uiPad", false); showScope = (bool) t.getProperty ("uiScope", false); scopeMode = juce::jlimit (0, 3, (int) t.getProperty ("uiScopeMode", 0)); padX = juce::jlimit (0, kNumMacros - 1, (int) t.getProperty ("uiPadX", 0)); padY = juce::jlimit (0, kNumMacros - 1, (int) t.getProperty ("uiPadY", 1)); if (padX == padY) padY = padX == 1 ? 0 : 1; patchKey = t["patch"].toString(); otherPatchKey = t["patchB"].toString(); rack.setLive ((bool) t.getProperty ("live", false)); rack.fromTree (t); rack.slotsFromTree (t); rack.resetHistory();
}

void RafProcessor::setStateInformation (const void* data, int size)
{
    auto x = getXmlFromBinary (data, size); if (x == nullptr) return; auto t = juce::ValueTree::fromXml (*x); if (! t.hasType ("RAF")) return;
    if (juce::MessageManager::existsAndIsCurrentThread()) { { const juce::ScopedLock sl (pendingLock); pendingState = {}; } applyState (t); return; }

    // VST3 plugins can be loaded on the message thread only: hold the state and apply it there
    { const juce::ScopedLock sl (pendingLock); pendingState = t; }
    juce::MessageManager::callAsync ([this, a = alive] { if (! *a) return; juce::ValueTree p; { const juce::ScopedLock sl (pendingLock); p = pendingState; } if (p.isValid()) { applyState (p); const juce::ScopedLock sl (pendingLock); if (pendingState == p) pendingState = {}; } });
}

juce::AudioProcessorEditor* RafProcessor::createEditor() { return new RafEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RafProcessor(); }
