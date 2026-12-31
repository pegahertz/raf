#pragma once
#include "UiRack.h"
#include "PatchBrowser.h"
#include "LiveViews.h"

class RafEditor;
// Drawer that shows a loaded plugin's interface inside Raf
struct HostDrawer : juce::Component
{
    HostDrawer (RafEditor&, HostedModule::Ptr);
    void paint (juce::Graphics&) override; void resized() override; void childBoundsChanged (juce::Component*) override;
    static constexpr int headerH = 28, pad = 8;
    RafEditor& owner; HostedModule::Ptr module; juce::TextButton popup; IconButton close { IconButton::close, "Close embedded plugin" }; bool laying = false;
};

// Current reduction of the master protection (dB): a thin strip, repainted only when it changes
struct GuardMeter : juce::Component, private Ticker
{
    explicit GuardMeter (Ui& u) : ui (u) { setInterceptsMouseClicks (false, false); ui.tickers.add (this); } ~GuardMeter() override { ui.tickers.remove (this); }
    void paint (juce::Graphics&) override; float value() const { return shown; }
private:
    void tick() override; Ui& ui; float shown = 0; bool on = false;
};

class RafEditor : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::ChangeListener, public juce::Timer
{
public:
    explicit RafEditor (RafProcessor&);
    ~RafEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void toggleEmbed (HostedModule*); void closeDrawer (bool restoreSize = true); void fitDrawer(); HostDrawer* getDrawer() const { return drawer.get(); }
    void setCompact (bool); bool isCompact() const { return ui.compact; }      // thin horizontal panel
    void toggleEditor (Module*); void closeEditor(); ModuleEditor* getEditor() const { return editor.get(); }      // Large editor of Pro EQ and Time Shaper
    void setPad (bool); void setScope (bool); MonitorDock& getDock() const { return *dock; }      // X/Y Pad and oscilloscope
private:
    void watchDelta(); void watchMatch(); juce::TextButton match; int matchSeen = 0, matchShow = 0; void applyMode(); int shownLaneCount() const; bool switching = false;
    void changeListenerCallback (juce::ChangeBroadcaster*) override; void buildUi(); void themeMenu();
    juce::SharedResourcePointer<ThemeManager> themes; std::unique_ptr<HostDrawer> drawer; juce::Rectangle<int> lanesArea, beforeDrawer; std::unique_ptr<juce::FileChooser> chooser; juce::TextButton themeButton;
    void timerCallback() override; void sync(); void openBrowser(); void openSave(); void closeOverlay(); void placeOverlay(); void loadPatch (const PatchInfo&); void initPatch(); void stepPatch (int delta); void checkMissing(); std::function<void()> afterLoad();
    void pickSlot (int); void copySlot(); juce::TextButton slotA, slotB, slotCopy; int ownerCheck = 0;
    juce::SharedResourcePointer<PatchLibrary> patches; Scrim scrim; std::unique_ptr<PatchBrowser> browser; std::unique_ptr<SavePanel> savePanel; std::unique_ptr<Notice> notice; Logo logo;
    RafProcessor& proc; RafLook look; Ui ui;
    // everything registered in ui.tickers is declared AFTER ui: those go first, ui last
    std::unique_ptr<ModuleEditor> editor; std::unique_ptr<GuardMeter> guardMeter; std::unique_ptr<MonitorDock> dock; juce::OwnedArray<LaneView> lanes; juce::OwnedArray<LaneTab> laneTabs; juce::OwnedArray<FlowLink> flows; juce::TextButton addLane, viewFull, viewCompact, modeLanes, modeMulti, modeMs; std::unique_ptr<ModStrip> strip;
    juce::OwnedArray<ParamControl> macroKnobs, masterKnobs; juce::OwnedArray<SourceHandle> macroHandles; juce::OwnedArray<juce::Label> macroLabels;
    std::unique_ptr<SplitBar> splitBar; juce::TextButton preset, save, live; struct LiveTag : juce::Component { LiveTag() { setInterceptsMouseClicks (false, false); } void paint (juce::Graphics& g) override { g.setColour (col::panel); g.fillRect (getLocalBounds()); g.setColour (col::macro); g.setFont (uiFont (9.5f, true)); g.drawText ("LIVE: OFF", getLocalBounds(), juce::Justification::centred, false); } } guardLive; IconButton prev { IconButton::prev, "Previous patch" }, next { IconButton::next, "Next patch" }, undo { IconButton::undo, "Undo (Ctrl+Z)" }, redo { IconButton::redo, "Redo (Ctrl+Y)" };
    IconButton padOn { IconButton::pad, "X/Y Pad: drag two macros at once" }, scopeOn { IconButton::scope, "Oscilloscope and stereo correlation" }, deltaOn { IconButton::delta, "Delta: hear only what the whole rack changes" }; juce::TextButton deltaNote; juce::Rectangle<int> toolArea; int deltaBeat = 0;
    juce::TooltipWindow tips { this, 600 }; Level mIn, mOut; juce::Rectangle<int> meterArea, hintArea, macroBox[kNumMacros]; int lastAssign = -1;
};
