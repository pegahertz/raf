#pragma once
#include "Core.h"

struct ModuleInfo
{
    juce::String type, name, category;
    std::function<Module*()> create;
};

// List of the built-in effects (in category order)
const std::vector<ModuleInfo>& getModuleRegistry();
Module::Ptr createInternalModule (const juce::String& type);
juce::String getModuleCategory (const juce::String& type);
