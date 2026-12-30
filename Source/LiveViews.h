#pragma once
#include "ModuleViews.h"
#include "PitchTracker.h"

// Live screens. Shared rule: the audio thread writes measurements only while a screen asks for them (LiveTap / ScopeTap),
// a screen writes only the new part to pixels and draws nothing when nothing changed.

bool onScreen (const juce::Component&);      // visible and not outside the scrolled area

// Scrolling image: every frame the old columns move left and only the new ones are painted at the right
class RollImage
{
public:
    struct Cell { float in = 0, out = 0, cut = 0; };
    struct Pixel { float r = 0, g = 0, b = 0, a = 0; void over (juce::Colour c, float alpha); int argb() const; };      // premultiplied
    using Painter = std::function<void (const Cell& now, const Cell& before, float height, std::vector<Pixel>& column)>;

    bool pull (const LiveTap&, juce::Rectangle<float> area, float scale, const Painter&);      // true: the picture changed
    void draw (juce::Graphics&, juce::Rectangle<float> area);
    void clear() { pixels.clear(); }
    float cut() const { return recent; }                      // largest reduction of the last 0.2 s, dB

private:
    std::vector<int> pixels; std::vector<Pixel> column; juce::Image image; int W = 0, H = 0, still = 0; juce::uint32 seen = 0; float scale = 1, carry = 0, recent = 0, held[12] {}; int heldAt = 0; Cell last; bool dirty = false;
};

// Compressor: input / output silhouettes, reduction curve from the top, draggable threshold.  Limiter and master protection: wave peaks, ceiling line, the clipped part in another colour
class RollGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Spec { LiveTap* tap = nullptr; bool clip = false; Param::Ptr line; std::function<float()> ceiling; juce::Colour colour; juce::String title; };      // line: the dragged setting (dB); ceiling: a fixed ceiling without a setting
    RollGraph (Ui&, Spec); ~RollGraph() override { if (dragging) spec.line->gesture (false); }
    void step(); void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    float lineY() const; float dbAt (float y) const; static constexpr float floorDb = -60, topDb = 3, cutRange = 24; float reading() const { return roll.cut(); }
private:
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (1.5f); } float lineDb() const; float zoom() const; void paintLevels (const RollImage::Cell&, const RollImage::Cell&, float, std::vector<RollImage::Pixel>&) const; void paintClip (const RollImage::Cell&, float, std::vector<RollImage::Pixel>&) const;
    Ui& ui; Spec spec; RollImage roll; Cached back, marks; float scale = 1, shownLine = 1.0e9f, shownZoom = 1, gripY = 0, lastY = 0; int shownCut = -1, beat = 0; bool hot = false, dragging = false;
};

struct DynView : ModuleView
{
    DynView (Ui&, Module&); void refresh() override { graph.step(); } int height() const override { return 84; } float stretch() const override { return 1.15f; } void resized() override { graph.setBounds (getLocalBounds()); }
    Module::Ptr keep; RollGraph graph;
};

// Mini oscilloscope and stereo correlation
class ScopeView : public juce::Component
{
public:
    explicit ScopeView (Ui&);
    void step(); void paint (juce::Graphics&) override; void resized() override;
    float correlation() const { return corr; } float phaseError() const { return drift; } float hertz() const { return hz; }
private:
    enum { pitch, quarter, half, bar }; void setMode (int); void locked (juce::uint32 head); void swept (juce::uint32 from, juce::uint32 head); void column (juce::Image::BitmapData&, int x, float top, float bottom) const; void fit();
    juce::Rectangle<int> plot() const { return getLocalBounds().withTrimmedTop (20).withTrimmedBottom (15); } juce::Rectangle<int> meter() const { return getLocalBounds().removeFromBottom (13); }
    Ui& ui; juce::TextButton modes[4]; PitchDetector finder; std::vector<float> a, b, low, high; juce::Image image; Cached back; double rate = 0, ll = 0, rr = 0, lr = 0; juce::uint32 seen = 0; int W = 0, H = 0, head = -1, quiet = 0; float scale = 1, drawn = 1, corr = 1, shownCorr = -9, hz = 0, top = 0, drift = 0, gain = 1; int unread = 0, turn = 0, toldAt = -9; bool started = false; juce::String note;
};

// Drives two Macros with one point. FL automation goes through the Macro parameters; a drag is a single undo step
class XYPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit XYPad (Ui&); ~XYPad() override { release(); }
    void step(); void paint (juce::Graphics&) override; void resized() override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void assign (bool vertical, int macro); juce::Rectangle<float> field() const { return getLocalBounds().toFloat().withTrimmedTop (20).withTrimmedBottom (18).reduced (6, 2); }
private:
    void release(); Param& param (bool vertical) const; void move (juce::Point<float>); void choose (bool vertical); Ui& ui; juce::TextButton x, y; bool dragging = false; float shownX = -1, shownY = -1; juce::String told; Cached back;
};

// Strip that opens under the Macro row (side column in Compact). A closed part has no component and costs nothing
class MonitorDock : public juce::Component, private Ticker
{
public:
    explicit MonitorDock (Ui&);
    ~MonitorDock() override;
    void sync();                                              // builds according to proc.showPad / showScope
    bool any() const { return pad != nullptr || scope != nullptr; } static constexpr int fullH = 132, slimW = 250;
    void resized() override; void paint (juce::Graphics&) override;
    std::unique_ptr<XYPad> pad; std::unique_ptr<ScopeView> scope; std::unique_ptr<RollGraph> clip;
private:
    void tick() override; Ui& ui; int shownGuard = 0; juce::Rectangle<int> boxes[2];
};
