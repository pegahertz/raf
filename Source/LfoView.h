#pragma once
#include "MsegEditor.h"

// LFO screen, same grid language as Step Seq. Grid, curve and fill are kept in an image; while playing only the old and new column of the play line are refreshed.
// With Custom (MSEG) selected the same screen becomes the editor
class LfoView : public MsegEditor
{
public:
    LfoView (Ui&, Modulator&);
    void refresh() override; void paint (juce::Graphics&) override; juce::PopupMenu buildMenu (juce::Point<float> at) override;
    bool custom() const { return drawn->base >= 0.5f; }

private:
    Mseg& curve() const override { return *mod.mseg(); } bool editable() const override { return custom(); }
    void still (juce::Graphics&, juce::Rectangle<int>) const; void setCustom();
    Modulator& mod; Modulator::Ptr keep; Param *drawn, *uni, *phase, *shapeP; Cached im; float shown = -1, headX = -1, headY = 0;
};