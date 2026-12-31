#pragma once
#include "EnvelopeView.h"
#include "LfoView.h"
#include "ModuleViews.h"

class ModuleCard : public juce::Component, private Ticker
{
public:
    ModuleCard (Ui&, Module::Ptr);
    ~ModuleCard() override;
    int  idealHeight (int width) const; int idealWidth (int height, int viewWidth) const; bool hasView() const { return view != nullptr; }      // Full: vertical list, Compact: horizontal strip
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override;
    Module::Ptr module; juce::PopupMenu menu();
    static constexpr int headerH = 26, cellH = 60, foldedW = 30;
private:
    void tick() override; void rebuildParams(); int visibleHash() const; void showMenu() { menu().showMenuAsync (juce::PopupMenu::Options()); } void layoutParent(); void toggleCollapsed(); int columns (int width) const { return juce::jmax (3, (width - 8) / 66); } int buttonsH() const { return hosted == nullptr ? 0 : hosted->inst ? 28 : 58; } int rowsIn (int height) const { const int h = height - headerH - buttonsH() - 6; return h / 54 >= 2 ? h / 54 : h >= 92 ? 2 : 1; } bool tight() const { return getWidth() < 100; } bool folded() const { return ui.compact && module->collapsed; } bool onHeader (int y) const { return y < headerH || folded(); }
    Ui& ui; HostedModule* hosted = nullptr; std::unique_ptr<ModuleView> view; juce::OwnedArray<ParamControl> controls; IconButton power { IconButton::power, "On / off (bypass)" }, close { IconButton::close, "Remove" }, delta { IconButton::delta, "Delta: hear only what this effect changes", col::warn };
    juce::TextButton open, embed, learn; juce::PopupMenu paramList(); void pin (int paramIndex); int hash = -1; bool dragging = false, headerOver = false, lastBypass = false, lastDelta = false, lastLive = false; juce::Colour colour;
};

class LaneView : public juce::Component, public juce::DragAndDropTarget, private Ticker
{
public:
    LaneView (Ui&, Lane&);
    ~LaneView() override;
    void sync();
    void paint (juce::Graphics&) override; void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("mod:"); }
    void itemDragMove (const SourceDetails&) override; void itemDragExit (const SourceDetails&) override { dropIndex = -1; repaint(); }
    void itemDropped (const SourceDetails&) override;
    void openBrowser (juce::Component* anchor, int position);
    Lane& lane; static constexpr int headerH = 30, footerH = 66;
private:
    void tick() override; int indexAt (juce::Point<int>) const; void layoutRow (juce::Rectangle<int>); void addHosted (const juce::String& path, int position); void loadPath (const juce::String& path, int position);
    Ui& ui; struct Content : juce::Component { std::function<void (juce::Graphics&)> onPaint; void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); } }; juce::Viewport view; Content content; juce::OwnedArray<ModuleCard> cards; juce::TextButton add;
    IconButton on { IconButton::power, "Lane on / off (bypass)", col::led }, mute { IconButton::mute, "Mute", col::muteOn }, solo { IconButton::solo, "Solo", col::solo }, remove { IconButton::close, "Remove empty lane" };
    juce::OwnedArray<ParamControl> mix; int dropIndex = -1, band = 0; Level meter; int railLevel = -1; bool shownOn = true; juce::Rectangle<int> meterArea() const; bool parallelSide() const; std::unique_ptr<juce::FileChooser> chooser;
};

// Compact: lane / band tab. Click = show its effects; an effect dropped on it moves to that lane
class LaneTab : public juce::Component, public juce::SettableTooltipClient, public juce::DragAndDropTarget, private Ticker
{
public:
    LaneTab (Ui&, Lane&, std::function<void()> onPick);
    ~LaneTab() override;
    void paint (juce::Graphics&) override; void resized() override; void mouseDown (const juce::MouseEvent&) override;
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("mod:"); }
    void itemDragEnter (const SourceDetails&) override { drop = true; repaint(); } void itemDragExit (const SourceDetails&) override { drop = false; repaint(); } void itemDropped (const SourceDetails&) override;
    Lane& lane;
private:
    void tick() override; int index() const { return lane.id - kLaneIdBase; } juce::String title() const; juce::Rectangle<int> bar() const { return { 6, getHeight() - 6, getWidth() - 12, 3 }; }
    Ui& ui; std::function<void()> pick; IconButton on { IconButton::power, "Lane on / off (bypass)", col::led }, mute { IconButton::mute, "Mute", col::muteOn }, solo { IconButton::solo, "Solo", col::solo }; Level meter; int shown = -1; bool drop = false;
};

// Signal path between two lanes: serial (arrow) or parallel (||). A click switches it
class FlowLink : public juce::Button, private Ticker
{
public:
    FlowLink (Ui&, int leftLane);
    ~FlowLink() override;
    void paintButton (juce::Graphics&, bool over, bool down) override; static constexpr int gapW = 22;
private:
    void tick() override; bool fixed() const { return index < ui.rack.getBands(); } bool parallel() const { return fixed() ? index < ui.rack.getBands() - 1 : ui.rack.lane (index).link.load(); }
    Ui& ui; int index; float level = 0; int shown = -1;
};

class ModulatorCard : public juce::Component, private Ticker
{
public:
    ModulatorCard (Ui&, Modulator::Ptr);
    ~ModulatorCard() override;
    void paint (juce::Graphics&) override; void resized() override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; void mouseDoubleClick (const juce::MouseEvent&) override;
    Modulator::Ptr mod; bool wide() const { return envView != nullptr || (lfoView && lfoView->custom()); } int idealWidth() const { return wide() ? 500 : 240; }
private:
    void tick() override; void rebuildParams(); int visibleHash() const; void drawStep (juce::Point<float>, bool snap); void patternMenu(); int steps() const; bool bipolar() const; int playingStep() const; int columns() const { const int n = controls.size(); return lfoView && lfoView->custom() && getWidth() >= 440 ? juce::jmax (1, n) : juce::jmax (4, (n + 1) / 2); } struct PitchTracker* tracker() const; void paintPitch (juce::Graphics&, juce::Rectangle<float>, juce::Colour); int displayH() const { return mod->type != "steps" && ! lfoView ? 48 : lfoView && lfoView->custom() ? juce::jlimit (48, 150, getHeight() - (columns() >= controls.size() ? 96 : 134)) : juce::jlimit (48, 92, getHeight() - 134); } juce::Rectangle<int> display() const { return { 6, 26, getWidth() - 12, displayH() }; }
    Ui& ui; SourceHandle handle; IconButton close { IconButton::close, "Remove modulator" }; juce::OwnedArray<ParamControl> controls; int hash = -1; std::vector<float> history; std::unique_ptr<EnvelopeView> envView; std::unique_ptr<LfoView> lfoView; juce::TextButton grid4; bool shownWide = false; bool drawing = false, erasing = false; int lastStep = -1, playing = -1; float shown = -1, lastV = 0; bool lastConnected = true; StepGrid grid;
};

// Small tile for modulators that do not fit: click = open its editor, drag = connect to a knob
class ModTile : public juce::Component, public juce::SettableTooltipClient, private Ticker
{
public:
    ModTile (Ui&, Modulator::Ptr, std::function<void()> onPick);
    ~ModTile() override;
    void paint (juce::Graphics&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override; Modulator::Ptr mod;
private:
    void tick() override; Ui& ui; std::function<void()> pick; bool dragged = false; float shown = -9;
};

class ModStrip : public juce::Component
{
public:
    explicit ModStrip (Ui&);
    void sync(); void resized() override; void paint (juce::Graphics&) override;
private:
    void addMenu(); Ui& ui; juce::OwnedArray<ModulatorCard> cards; juce::OwnedArray<ModTile> tiles; juce::TextButton add;
};
