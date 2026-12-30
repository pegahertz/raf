#pragma once
#include "Core.h"

constexpr int kSeqSteps = 32;

struct ModulatorInfo
{
    juce::String type, name, hint;
    std::function<Modulator*()> create;
};

const std::vector<ModulatorInfo>& getModulatorRegistry();
Modulator::Ptr createModulator (const juce::String& type);
