#pragma once
#include "Core.h"
#include <optional>

// Reads a value typed by the user: "1.5k", "-6 dB", "45%", "250 ms", "A4".
// Unreadable text returns empty; the caller keeps the old value. ParamDef::read uses these.
namespace ValueText
{
    enum class Unit { none, hz, db, percent, ms, other };

    // value is in the base unit (kHz -> Hz, s -> ms). The decimal separator may be a point or a comma
    struct Quantity { double value = 0, scale = 1; Unit unit = Unit::none; juce::String suffix; };

    juce::String clean (const juce::String&);                   // lower case, no spaces, one kind of minus sign
    std::optional<Quantity> quantity (const juce::String&);
    std::optional<double> midiNote (const juce::String&);       // A4 = 69 = 440 Hz; "F#2", "Bb3", "B5 +21c"
}
