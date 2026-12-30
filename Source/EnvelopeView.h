#pragma once
#include "UiCommon.h"
#include "Envelope.h"

// Envelope graph: time ruler, grid, breakpoints and live position
class EnvelopeView : public juce::Component
{
public:
    EnvelopeView (Ui& u, Envelope& e) : ui (u), env (e) { setRepaintsOnMouseActivity (true); }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void refresh();                                     // from the UI timer

    struct Tick { double at; juce::String text; };      // at: seconds
    static std::vector<Tick> labelCandidates (const EnvelopeShape&);     // most important first
    static juce::String timeText (double seconds);      // 250ms, 1.20s
    static juce::String barText (double beats);         // 1/8, 3/8, 1 Bar, 1+1/2 Bar
    EnvelopeShape shape() const;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (10, 0).withTrimmedTop (17).withTrimmedBottom (15); }

private:
    juce::String describe (const EnvelopeShape&, double seconds, bool withMs) const;
    Ui& ui; Envelope& env; int lastHits = 0; float flash = 0, headX = -1; juce::uint64 shownKey = 0; bool wasOver = false; Cached plotImage; juce::Path area; Key staticKey() const; float headAt (const EnvelopeShape&) const; void paintCurve (juce::Graphics&, const EnvelopeShape&); void paintMarks (juce::Graphics&, const EnvelopeShape&, bool hover);
};
