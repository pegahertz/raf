#pragma once
#include "ModuleViews.h"
#include "Granulator.h"

// Waveform image: each column is a single peak value. The image is made of narrow tiles; live, the tiles slide left and only the rightmost one is
// repainted (uploading a large image to the graphics card every frame costs more than the rest of the drawing). A sound file is drawn once
class WaveImage
{
public:
    bool live (const Granulator&, int w, int h, juce::Colour);              // true: the picture changed
    bool file (const GrainSample&, int w, int h, juce::Colour);
    void draw (juce::Graphics&, juce::Rectangle<float> area, float scale);
private:
    struct Tile { std::vector<int> px; juce::Image im; juce::int64 index = 0; bool used = false, dirty = false; };
    bool fit (int w, int h, juce::Colour, int tileWidth); void column (juce::int64 at, float peak);
    std::vector<Tile> tiles; std::vector<int> shade; int W = 0, H = 0, T = 0, epoch = -1; juce::int64 first = 0; juce::Colour colour; const void* source = nullptr; bool idle = false;
};

// Waveform, playing grains, Position and Spray. Small on the card, wide in the large editor; sound files are dropped here.
// A grain: its place is where it reads, its height the pan (top: left), its size the current window level, its tail the speed and direction
class GrainView : public ModuleView, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    GrainView (Ui&, Granulator&, bool large = false);
    void refresh() override; void paint (juce::Graphics&) override; int height() const override { return 84; } float stretch() const override { return 1.2f; } void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override; void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { over = true; repaint(); } void fileDragExit (const juce::StringArray&) override { over = false; repaint(); }
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override; void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void load (const juce::File&); void choose(); void unload(); juce::PopupMenu menu();

    enum Part { none, position, spray }; Part partAt (juce::Point<float>) const; juce::Rectangle<float> plot() const; float xOf (float at) const { const auto p = plot(); return p.getX() + at * p.getWidth(); }
    float start() const; float head() const; float reach() const;      // 0..1: the Position setting, the current place including the scan, the width of Spray to one side
    bool sampleMode() const; float seconds() const;

private:
    Param& placeParam() const; Param& sprayParam() const { return *g.params[Granulator::spray]; } bool frozen() const; void set (juce::Point<float>, bool first); void still (juce::Graphics&) const; juce::String timeText (float at) const;
    Ui& ui; Granulator& g; Module::Ptr keep; const bool large; bool over = false; Part hover = none, held = none; float scale = 1, grabX = 0, grabSpray = 0; bool relative = false; juce::uint64 shown = 0; WaveImage wave; Cached back, note; IconButton expand { IconButton::expand, "Open the large editor" }; std::unique_ptr<juce::FileChooser> chooser;
};

class GranulatorEditor : public ModuleEditor, public juce::FileDragAndDropTarget
{
public:
    GranulatorEditor (Ui&, Module::Ptr); GrainView wave; ParamRows rows;
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return wave.isInterestedInFileDrag (f); } void filesDropped (const juce::StringArray& f, int x, int y) override { wave.filesDropped (f, x, y); }
    void fileDragEnter (const juce::StringArray& f, int x, int y) override { wave.fileDragEnter (f, x, y); } void fileDragExit (const juce::StringArray& f) override { wave.fileDragExit (f); }
private:
    void update() override; void layout (juce::Rectangle<int> header, juce::Rectangle<int> body) override; juce::String info() const override; Granulator& g; juce::TextButton file, remove;
};
