#pragma once
#include "ModuleViews.h"
#include "Spectral.h"

// Live spectrum with semitone columns (20 Hz - 20 kHz, 120 columns). Pale: input, bright: output. With a scale selected the allowed notes are marked
// and the others fade. The Gate line can be dragged (double-click: off). In the large editor the keys at the bottom pick the Root
class SpectralView : public ModuleView, public juce::SettableTooltipClient
{
public:
    SpectralView (Ui&, Spectral&, bool large = false);
    void refresh() override; void paint (juce::Graphics&) override; void resized() override; int height() const override { return 96; } float stretch() const override { return 1.3f; }
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; juce::PopupMenu menu();

    static constexpr int low = 16, bars = 120; static constexpr float floorDb = -90;      // low: MIDI number of the first column
    juce::Rectangle<float> plot() const, keys() const; float xOf (float note) const { const auto p = plot(); return p.getX() + (note - low + 0.5f) / bars * p.getWidth(); } float gateY() const; int noteAt (float x) const;
    float level (int note, bool output) const { return shown[output ? 1 : 0][juce::jlimit (0, bars - 1, note - low)]; }      // 0..1, for the tests

private:
    bool measure(); void still (juce::Graphics&) const; int scaleNow() const; int rootNow() const; bool frozen() const; bool onGate (juce::Point<float>) const; void setGate (float y); void pick (int param, int value); juce::String noteText (int note) const;
    Ui& ui; Spectral& s; Module::Ptr keep; const bool large; float shown[2][bars] {}, grab = 0; juce::uint32 seen = 0; int idle = 0, hover = -1; bool overLine = false, held = false; juce::uint64 key = 0; Cached back, note; IconButton expand { IconButton::expand, "Open the large editor" };
};

class SpectralEditor : public ModuleEditor
{
public:
    SpectralEditor (Ui&, Module::Ptr); SpectralView view; ParamRows rows;
private:
    void update() override; void layout (juce::Rectangle<int> header, juce::Rectangle<int> body) override; juce::String info() const override; Spectral& s;
};
