#pragma once
#include "ModuleViews.h"
#include "ProEq.h"

// Curve + spectrum. Small on the card, wide in the large editor. The grid is kept in an image; the curves become an image once they rest,
// and the spectrum is refreshed only while there is sound.
// Double-click: add a band (on a node: 0 dB), drag: Freq / Gain (Shift: fine, Alt: listen to the band while held), wheel: Q, right-click: menu
// For a dynamic band the space between the resting and the current curve fills up; in the large graph the detector level and a draggable threshold appear on the left
// Large graph only: a ghost band shows what a double-click would add; near the curve a single drag pulls a new band out of it.
// The selected band has four small buttons beside its node, and a dynamic one a handle for its Range
class EqGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct NodeBar : juce::Component
    {
        explicit NodeBar (EqGraph&); void paint (juce::Graphics&) override; void resized() override; void sync(); static constexpr int w = 82, h = 22;
        EqGraph& graph; IconButton on { IconButton::power, "Bypass this band" }, solo { IconButton::solo, "Listen to this band only (S)", col::solo }, dyn { IconButton::dynamic, "Dynamic: the band reacts to the level" }, remove { IconButton::close, "Delete band" };
    };
    static inline bool (*pointerInside)() = nullptr;      // tests answer for their own mouse here, which is not the real one
    NodeBar bar; bool ghostShown() const { return ghost; } bool ghostGrabs() const { return ghost && grab; } juce::Point<float> ghostPoint() const { return ghostAt; } juce::String ghostText() const; const eq::Spec& ghostSpec() const { return phantom; }
    juce::Point<float> rangeHandle (int band) const; bool hasRangeHandle (int band) const; static juce::Colour sideColour(); float sideLevel (float x) const; bool frozen = false; bool drawsSide() const { return sideOn; }
    EqGraph (Ui&, ProEq&, bool large);
    void refresh(); void paint (juce::Graphics&) override; void resized() override;
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::PopupMenu bandMenu (int band); juce::PopupMenu emptyMenu (juce::Point<float> at); juce::PopupMenu spectrumMenu(); static juce::Colour colour (int band); static juce::Colour channelColour (int chan);
    void toggleSolo(); juce::Rectangle<float> thresholdBar() const; float thresholdY (float db) const; static juce::String noteText (float hz); juce::String readout (int band) const;
    int addBand (int type, float hz, float gain); void removeBand (int band); juce::Point<float> node (int band) const; int hitAt (juce::Point<float>) const; juce::Rectangle<float> plot() const;
    float xOf (float hz) const, yOf (float db) const, hzOf (float x) const, dbOf (float y) const; float range() const { return span; }
    juce::Range<float> soloZone() const; static int autoType (float hz);      // soloZone: audible range of the soloed band (Hz), empty without solo.  autoType: type of a band added with a double-click
    juce::Rectangle<float> thresholdLabel() const, cornerLabel() const;
    float curveDb (float x) const; float specLevel (float x, bool post) const;      // for the tests: the drawn sum curve and spectrum height

private:
    void still (juce::Graphics&) const; void curves (juce::Graphics&); void lines (juce::Graphics&) const; void fills (juce::Graphics&, bool working) const; void fill (juce::Graphics&, int band, juce::Rectangle<float> plot, float zero) const; Cached resting; juce::uint64 restKey = 0; void spectrum (juce::Graphics&); bool analyse(); float loudest() const; void response (const eq::Spec&, std::vector<float>& db) const; juce::Path trace (const std::vector<float>&) const; bool pickRange(); void setHover (int); void drop(); void set (int band, int field, float value); void meter (juce::Graphics&) const; void listened (juce::Graphics&) const; void bubble (juce::Graphics&, int band) const; int meterBand() const; bool overThreshold (juce::Point<float>) const;
    struct Shape { bool on = false, dyn = false, off = false; int chan = 0; eq::Spec spec, far, still; std::vector<float> db, limit, rest; }; Shape bands[ProEq::maxBands];      // for a dynamic band limit: the curve it can reach at most, rest: as if it never moved
    void haunt (juce::Point<float>); void unhaunt(); void paintGhost (juce::Graphics&); void placeBar(); bool underMouse() const; bool overRange (juce::Point<float>) const; void grip (int band, juce::Point<float> from);
    bool ghost = false, ghostMoved = false, grab = false, pulling = false, nearNode = false, justMade = false; /* justMade: a new band shows its buttons once the mouse has been away, so they are not in the way of the next one */ juce::Point<float> ghostAt, pullFrom; eq::Spec phantom; std::vector<float> phantomDb; int heldRange = -1; bool rangeHot = false;
    int heldThr = -1, soloWas = -1; bool listening = false; float meterDb = -100, meterThr = 1; int shownMeter = -1;
    Ui& ui; ProEq& q; Module::Ptr keep; const bool large; Cached back, fore; int mode = -1, hover = -1, held = -1, moving = 0, wheelIdle = 0; float span = 12; juce::uint64 shown = 0; int rev = 0; juce::Point<float> at, last; std::vector<float> hz, sum[2]; bool split = false, sides = false;
    juce::dsp::FFT fft; std::vector<juce::dsp::Complex<float>> in, out, sideIn, sideOut; std::vector<float> window, level[3], edge3, half3; bool sideOn = false; juce::uint32 seen = 0; bool quiet = true; int analyzer = 0; juce::Image pic; std::vector<float> edge, back2, half; std::vector<int> fullA, fullB; int specRev = 0, picRev = -1; float specTop = 0;
};

// The screen on the card
class ProEqView : public ModuleView
{
public:
    ProEqView (Ui&, ProEq&);
    void refresh() override { graph.refresh(); } void resized() override; int height() const override { return 118; } float stretch() const override { return 1.5f; } EqGraph graph;
private:
    IconButton expand { IconButton::expand, "Open the large editor" };
};

// The large editor: a wide graph, with the general settings and the selected band's knobs below
class ProEqEditor : public ModuleEditor
{
public:
    ProEqEditor (Ui&, Module::Ptr); void paint (juce::Graphics&) override; bool shortcut (const juce::KeyPress&) override; EqGraph graph;
private:
    void update() override; void layout (juce::Rectangle<int> header, juce::Rectangle<int> body) override; juce::String info() const override;
    void rebuild(); int state() const; ProEq& q; juce::OwnedArray<ParamControl> globals, controls; ParamControl* release = nullptr; juce::TextButton analyzer, add; IconButton solo { IconButton::solo, "Listen to this band only (S).  Alt + drag a node: listen while holding", col::solo }, remove { IconButton::close, "Delete band" }; int shown = -1; juce::Rectangle<int> chip;
};
