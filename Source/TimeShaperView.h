#pragma once
#include "ModuleViews.h"
#include "MsegEditor.h"
#include "TimeShaper.h"

// One curve of Time Shaper, drawn in the LFO's MSEG language. Touching a ready-made pattern copies it to Custom for editing.
// In a Time curve the top edge is the live sound and below it lies the past. While playing only the column of the play line is refreshed.
class ShaperCurve : public MsegEditor
{
public:
    ShaperCurve (Ui&, TimeShaper&, int which, bool large);
    void refresh() override; void paint (juce::Graphics&) override; juce::PopupMenu buildMenu (juce::Point<float> at) override; void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); } void mouseExit (const juce::MouseEvent& e) override { over = false; MsegEditor::mouseExit (e); repaint(); }
    void pick (int pattern); juce::PopupMenu patternMenu();

private:
    Mseg& curve() const override { return ts.curve[w]; } const Mseg::Points& shape() const override { return ts.points (w); } bool editable() const override { return true; } void beginEdit() override { ts.makeCustom (w); }
    void still (juce::Graphics&) const; bool handles() const { return ts.custom (w) || over; } juce::Colour colour() const { return col::category (w == TimeShaper::time ? "Time" : "Dynamics"); }
    TimeShaper& ts; Module::Ptr keep; const int w; const bool large; bool over = false; Cached im; juce::uint64 shown = 0; float headX = -1, headY = 0;
};

class TimeShaperView : public ModuleView
{
public:
    TimeShaperView (Ui&, TimeShaper&);
    void refresh() override { time.refresh(); volume.refresh(); } void resized() override; int height() const override { return 132; } float stretch() const override { return 1.4f; } ShaperCurve time, volume;
private:
    IconButton expand { IconButton::expand, "Open the large editor" };
};

class TimeShaperEditor : public ModuleEditor
{
public:
    TimeShaperEditor (Ui&, Module::Ptr); ShaperCurve time, volume;
private:
    void update() override; void layout (juce::Rectangle<int> header, juce::Rectangle<int> body) override; juce::String info() const override; TimeShaper& ts; juce::OwnedArray<ParamControl> controls; juce::TextButton snap[2], clear[2];
};
