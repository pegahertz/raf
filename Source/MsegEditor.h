#pragma once
#include "UiCommon.h"
#include "Mseg.h"

// Shared part of the point-based curve editor (LFO and Time Shaper): grid language, mouse behaviour, handles.
// Double-click: add / delete a point, drag: move, small handle: bend, Shift: no snapping
class MsegEditor : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit MsegEditor (Ui& u) : ui (u) {}
    virtual void refresh() = 0; virtual juce::PopupMenu buildMenu (juce::Point<float> at) = 0;
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::PopupMenu gridMenu(); static juce::String gridName (int g) { return g == 0 ? "Off" : "1/" + juce::String (g); }
    juce::Rectangle<float> plot() const; juce::Point<float> pos (float x, float y) const;      // 0..1 -> screen
    juce::Point<float> handle (int segment) const;                                             // curve handle

protected:
    enum Part { none, point, bend }; struct Hit { Part part = none; int i = -1; bool operator== (const Hit& o) const { return part == o.part && i == o.i; } };
    virtual Mseg& curve() const = 0;                                                           // the shape being edited
    virtual const Mseg::Points& shape() const { return curve().get(); }                        // the one on screen
    virtual bool editable() const = 0; virtual void beginEdit() {}                             // beginEdit: just before the first change
    float levelAt (float screenY) const; float xAt (float screenX) const; float snapLevel (float y, bool free) const;
    Hit hitAt (juce::Point<float>) const; void setHover (Hit); void apply (Mseg::Points); void erase (int i);
    juce::Rectangle<int> column (float x) const; juce::Path line() const;
    void paintGrid (juce::Graphics&, juce::Rectangle<int> box, int n, const juce::StringArray& labels) const; void paintLine (juce::Graphics&, const juce::Path&, juce::Colour) const; void paintHandles (juce::Graphics&, juce::Colour) const; void paintHead (juce::Graphics&, juce::Colour, float x, float y) const;
    Ui& ui; bool fromTop = false, gridLevels = false, moved = false; float gutter = 0; /* room for the axis labels on the right */ Hit hover, held; Mseg::Points before;      // fromTop: 0 at the top; gridLevels: the level snaps to the grid as well
};
