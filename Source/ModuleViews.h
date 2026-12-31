#pragma once
#include "UiCommon.h"

// The live screen on top of an effect card. Repainted only when what it shows changes.
struct ModuleView : juce::Component
{
    virtual void refresh() = 0; virtual int height() const { return 66; }
    virtual float stretch() const { return 1; }                   // Compact: width factor
};
std::unique_ptr<ModuleView> createModuleView (Ui&, Module*);      // nullptr for an effect without a screen

// The large editor that opens over the lanes: title strip + content
class ModuleEditor : public juce::Component, private Ticker
{
public:
    ModuleEditor (Ui&, Module::Ptr);
    ~ModuleEditor() override;
    void paint (juce::Graphics&) override; void resized() override; Module::Ptr module; static constexpr int headerH = 28; std::function<void()> onClose; virtual bool shortcut (const juce::KeyPress&) { return false; }
protected:
    virtual void update() = 0; virtual void layout (juce::Rectangle<int> header, juce::Rectangle<int> body) = 0; virtual juce::String info() const { return {}; } Ui& ui;
private:
    void tick() override; IconButton power { IconButton::power, "On / off (bypass)" }, close { IconButton::close, "Close (Esc)" }, delta { IconButton::delta, "Delta: hear only what this effect changes", col::warn }; juce::String told;
};
std::unique_ptr<ModuleEditor> createModuleEditor (Ui&, Module*);  // nullptr for an effect without a large editor
bool hasModuleEditor (const Module&);
bool paramShown (const Node&, const Param&);                      // its condition holds and it is on the card

// Settings below the large editor: grouped, wrapped into rows by width; those whose condition does not hold take no space
class ParamRows : public juce::Component
{
public:
    struct Group { const char* name; std::vector<int> params; };
    ParamRows (Ui&, Module&, std::vector<Group>, juce::Colour);
    void update(); std::function<void()> onChange;                // the visible settings changed: the height may change too
    int heightFor (int width, int most); void resized() override; void paint (juce::Graphics&) override; int rowCount() const { return rowsUsed; }
private:
    struct Box { int group = 0, first = 0, count = 0, row = 0; }; static constexpr int cell = 58, gap = 10, titleH = 12; int state() const; void rebuild(); void arrange (int width);
    Ui& ui; Module& m; std::vector<Group> groups; juce::Colour colour; juce::OwnedArray<ParamControl> controls; std::vector<Box> boxes; std::vector<juce::Rectangle<int>> titles; int shown = -1, rowsUsed = 1, rowH = 74;
};

// Shared step screen of Step Seq and Trance Gate: grid, gradient fill, bright top line. Everything static is kept in an image;
// while playing only the columns of the old and the new step are repainted.
struct StepGrid
{
    struct Look { int steps = 16; bool bipolar = false; juce::Colour colour; std::function<float (int)> value; std::function<float (float)> curve; };      // no curve if curve is empty
    static juce::Rectangle<float> plot (juce::Rectangle<int> box) { auto r = box.toFloat().reduced (4, 4); return r.withTrimmedBottom (r.getHeight() >= 34 ? 9.0f : 0.0f); }
    static int stepAt (juce::Rectangle<int> box, int steps, float x); static float valueAt (juce::Rectangle<int> box, float y, bool bipolar);
    static juce::Rectangle<int> column (juce::Rectangle<int> box, int steps, int i);      // area to repaint
    void paint (juce::Graphics&, juce::Rectangle<int> box, const Look&, int playing);
    // Fills all the steps between two mouse positions linearly
    static void line (int from, float a, int to, float b, const std::function<void (int, float)>& set);
private:
    void still (juce::Graphics&, juce::Rectangle<int> box, const Look&) const; static juce::Rectangle<float> cell (juce::Rectangle<float> plot, int steps, int i); Cached im;
};

// Trance Gate steps: drawn by dragging
class GateView : public ModuleView, public juce::SettableTooltipClient
{
public:
    GateView (Ui&, Module&);
    void refresh() override; void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
private:
    int steps() const; void draw (juce::Point<float>); Ui& ui; Module& m; Module::Ptr keep; int first, last = -1, playing = -1; bool drawing = false, toggled = false, erasing = false; float shown = -1, lastV = 0; StepGrid grid; int current() const;
};

// The crossover strip above the lanes in Multiband mode
class SplitBar : public juce::Component, private Ticker
{
public:
    explicit SplitBar (Ui&);
    ~SplitBar() override;
    void sync(); void resized() override; void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    static juce::String bandName (int bands, int i); static constexpr int barH = 58, slimH = 34;
private:
    void tick() override; int splits() const { return ui.rack.getBands() - 1; } float xOf (float hz) const; float hzOf (float x) const; int nearest (float x) const; void drag (float x);
    Ui& ui; juce::OwnedArray<ParamControl> knobs; juce::TextButton count, phase; bool swapped = false; int grabbed = -1; float shown = -1; juce::Rectangle<float> axis() const;
};
