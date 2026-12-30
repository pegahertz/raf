#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Every colour in Raf comes from here.
struct ThemePalette
{
    juce::Colour bg, panel, card, cardHi, line, track;      // background, lane, card, knob body, dark boxes, empty arc
    juce::Colour text, dim, accent, warn;
    juce::Colour led, muteOn, solo, link;                   // on/off LED, M, S, parallel bridge
    juce::Colour meters[6], sources[10], categories[8];     // categories: Filter, Distortion, Dynamics, Modulation, Pitch, Time, Utility, VST3
    bool ledForModules = false;                             // effect LEDs use 'led' instead of the category colour

    static ThemePalette rafDark();
    // From .flstheme text. Empty text: FL's default look, slate + orange/green
    static ThemePalette fromFl (const juce::String& themeText);

    static float contrast (juce::Colour, juce::Colour);     // WCAG ratio, 1..21
};

inline ThemePalette activeTheme { ThemePalette::rafDark() };        // message thread only

// The chosen theme is shared by all Raf windows; stored in %APPDATA%\Raf\settings.json
class ThemeManager : public juce::ChangeBroadcaster
{
public:
    enum Mode { rafDark, syncFl, fromFile };
    ThemeManager();

    void set (Mode, const juce::File& = {});
    void poll();                                            // called while the UI is open; looks at the file every 2 s at most
    Mode getMode() const { return mode; }
    juce::String label() const;
    static juce::File currentFlTheme();
    // Where to start looking for .flstheme files: next to FL's current theme, otherwise in the newest FL Studio installed under programs (empty: Program Files)
    static juce::File flThemeFolder (juce::File programs = {});

    static inline juce::File settingsOverride, flOverride;  // for the tests

private:
    bool apply (bool force);
    static juce::File settingsFile();
    Mode mode = rafDark; juce::File file; juce::Time stamp; bool existed = false; juce::uint32 lastPoll = 0;
};
