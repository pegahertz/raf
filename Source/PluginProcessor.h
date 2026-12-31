#pragma once
#include "Rack.h"

class RafProcessor : public juce::AudioProcessor
{
public:
    RafProcessor();
    ~RafProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;      // the host's own bypass: the clean sound, as late as the reported latency
    void setNonRealtime (bool b) noexcept override { AudioProcessor::setNonRealtime (b); rack.setNonRealtime (b); }

    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Raf"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return rack.tailSeconds(); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void pullHostParameters();                 // FL automation -> macro/master
    juce::AudioProcessorParameter* hostParameterFor (const Param&) const;      // the knob's counterpart in FL: macro, master, lane or bound Host Param; otherwise nullptr
    static void touch (juce::AudioProcessorParameter&);                         // a "touched" notification without changing the value: this parameter becomes Last tweaked in FL
    void macroRenamed();

    Rack rack;
    juce::AudioProcessorValueTreeState apvts;       // every parameter FL sees
    int uiWidth = 1240, uiHeight = 800, uiCompactW = 1200, uiCompactH = 360, uiLane = 0; bool uiCompact = false, showPad = false, showScope = false; int scopeMode = 0, padX = 0, padY = 1; juce::String patchKey, otherPatchKey, patchSearch; int patchFilter = 0;      // open patch and browser filter

private:
    juce::AudioProcessorEditor* createEditor() override;
    struct FlagLink { juce::AudioProcessorParameter* hp; Flag* flag; bool inverted; };
    std::vector<std::pair<juce::AudioProcessorParameter*, Param*>> links; std::vector<FlagLink> flags; juce::AudioProcessorParameter* hostParams[kNumHostSlots] {};
    juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    std::vector<float> monoR;
    juce::CriticalSection pendingLock; juce::ValueTree pendingState;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    void applyState (const juce::ValueTree&); void through (juce::AudioBuffer<float>&, juce::MidiBuffer&, bool bypass);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RafProcessor)
};
