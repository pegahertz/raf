#pragma once
#include "UiCommon.h"

// Darkens the rest of the window; a click closes the open panel
struct Scrim : juce::Component { std::function<void()> onClick; void paint (juce::Graphics& g) override { g.fillAll (col::bg.withAlpha (0.6f)); } void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); } };

class PatchBrowser : public juce::Component, private juce::ListBoxModel, private juce::KeyListener, private juce::Timer
{
public:
    explicit PatchBrowser (Ui&);
    void paint (juce::Graphics&) override; void resized() override; void parentHierarchyChanged() override; bool keyPressed (const juce::KeyPress&) override;
    std::function<void (const PatchInfo&)> onPick; std::function<void()> onInit, onClose;
    void setFilter (int); void reload(); void markCurrent();
    int numShown() const { return (int) shown.size(); } int rowOf (const juce::String& name) const; juce::Rectangle<int> rowArea (int row) const { return getLocalArea (&list, list.getRowPosition (row, true)); }
private:
    struct Tab : juce::Button { Tab (PatchBrowser& b, int i) : Button ({}), owner (b), index (i) {} void paintButton (juce::Graphics&, bool, bool) override; PatchBrowser& owner; int index, count = 0; };
    struct Row : juce::Component
    {
        explicit Row (PatchBrowser&); void paint (juce::Graphics&) override; void resized() override; void mouseEnter (const juce::MouseEvent&) override { repaint(); } void mouseExit (const juce::MouseEvent&) override { repaint(); } void mouseUp (const juce::MouseEvent&) override;
        juce::Rectangle<int> star() const { return { 0, 0, 34, getHeight() }; } juce::Rectangle<int> tools() const { return getLocalBounds().removeFromRight (124); } void update (int); void startRename();
        PatchBrowser& owner; int row = -1; juce::TextButton rename, remove; std::unique_ptr<juce::TextEditor> edit;
    };
    int getNumRows() override { return (int) shown.size(); } void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {} juce::Component* refreshComponentForRow (int, bool, juce::Component*) override; void backgroundClicked (const juce::MouseEvent&) override {}
    bool keyPressed (const juce::KeyPress&, juce::Component*) override; void timerCallback() override; void step (int); void pick (int row); juce::String filter() const { return PatchLibrary::filters()[ui.proc.patchFilter]; }
    Ui& ui; juce::SharedResourcePointer<PatchLibrary> lib; std::vector<PatchInfo> shown; int current = -1, pendingRow = -1, confirmRow = -1; juce::String problem;
    juce::TextEditor search; juce::ListBox list; juce::OwnedArray<Tab> tabs; juce::TextButton init, folder; IconButton close { IconButton::close, "Close (Esc)" };
};

// Name + category + description; saves under User with one click
class SavePanel : public juce::Component
{
public:
    explicit SavePanel (Ui&);
    void paint (juce::Graphics&) override; void resized() override; void parentHierarchyChanged() override { if (isShowing()) name.grabKeyboardFocus(); }
    std::function<void (const PatchInfo&)> onSaved; std::function<void()> onClose; juce::TextEditor name, description; juce::TextButton save;
private:
    void update(); void go(); Ui& ui; juce::SharedResourcePointer<PatchLibrary> lib; juce::OwnedArray<juce::TextButton> cats; juce::ToggleButton copy; juce::TextButton cancel; juce::String category, problem;
};

// A polite notice strip for a missing sample / plugin
class Notice : public juce::Component
{
public:
    Notice (Ui&, const juce::StringArray& lines);
    void paint (juce::Graphics&) override; void resized() override; std::function<void()> onClose, onLocate; int idealWidth() const;
private:
    juce::String text; juce::TextButton locate; IconButton close { IconButton::close, "Dismiss" };
};
