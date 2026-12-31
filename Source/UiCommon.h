#pragma once
#include "PluginProcessor.h"
#include "Presets.h"
#include "Theme.h"
#include "ValueBox.h"

namespace col
{
inline const juce::Colour &bg = activeTheme.bg, &panel = activeTheme.panel, &card = activeTheme.card, &cardHi = activeTheme.cardHi, &line = activeTheme.line, &text = activeTheme.text, &dim = activeTheme.dim,
                          &track = activeTheme.track, &macro = activeTheme.accent, &warn = activeTheme.warn, &led = activeTheme.led, &muteOn = activeTheme.muteOn, &solo = activeTheme.solo, &link = activeTheme.link;
void meter (juce::Graphics&, juce::Rectangle<float> bar, float value, bool vertical, float hold = 0);     // in the theme's level colours; hold: peak line
void surface (juce::Graphics&, juce::Rectangle<float>, float radius, juce::Colour);        // matte surface + 1 px highlight at the top
void frame (juce::Graphics&, juce::Rectangle<float>, float radius, float width, juce::Colour);      // frame inside r. Use this instead of drawRoundedRectangle when something translucent is painted over it: some graphics cards leave black 8x8 pixel squares there
void glow (juce::Graphics&, const juce::Path&, juce::Colour, float width, float strength = 1);
float contrast (juce::Colour, juce::Colour);               // WCAG ratio, 1..21
juce::Colour ink (juce::Colour ground);                    // the most readable text colour on a solid colour (dark or white)
juce::Colour source (const Rack&, int sourceId);
juce::Colour category (const juce::String&);
}

// Choice list menu; split into submenus when there are choiceGroups
juce::PopupMenu choiceMenu (const ParamDef&, int current, std::function<void (int)> pick);

// Fonts embedded in the plugin; released when the last UI closes
struct Faces { Faces(); juce::Typeface::Ptr mono, medium, bold; juce::Image logo; };
juce::Font uiFont (float height, bool bold = false);      // Space Grotesk: titles and text
juce::Font monoFont (float height);                       // JetBrains Mono: labels and numbers

// Keeps static drawing in an image: in a live UI only the moving part is drawn every frame
struct Key { juce::uint64 h = 1469598103934665603ull; Key& operator<< (juce::uint32 v) { h = (h ^ v) * 1099511628211ull; return *this; } Key& operator<< (int v) { return *this << (juce::uint32) v; } Key& operator<< (float v) { juce::uint32 b; std::memcpy (&b, &v, 4); return *this << b; } Key& operator<< (juce::Colour c) { return *this << c.getARGB(); } };
struct Cached
{
    juce::Image im; juce::uint64 key = 0; float scale = 0; int w = 0, h = 0;
    template <typename F> void draw (juce::Graphics& g, juce::Rectangle<int> area, const Key& k, F&& paint)
    {
        const float s = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); if (area.isEmpty()) return;
        if (! im.isValid() || k.h != key || ! juce::exactlyEqual (s, scale) || w != area.getWidth() || h != area.getHeight()) { key = k.h; scale = s; w = area.getWidth(); h = area.getHeight(); juce::Image soft (juce::Image::ARGB, (int) std::ceil ((float) w * s), (int) std::ceil ((float) h * s), true, juce::SoftwareImageType {}); { juce::Graphics q (soft); q.addTransform (juce::AffineTransform::scale (s)); paint (q); } im = juce::NativeImageType {}.convert (soft); }      // drawn on the CPU: the same result every time
        g.setOpacity (1.0f); g.drawImageTransformed (im, juce::AffineTransform::scale (1.0f / s).translated (area.getPosition().toFloat()));
    }
};

// Level meter: slow fall + peak line
struct Level { float v = 0, hold = 0; int age = 0; static float norm (float peak) { return juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (peak, -60.0f) + 60) / 66); } bool step (float peak); };

struct RafLook : juce::LookAndFeel_V4
{
    juce::SharedResourcePointer<Faces> faces;
    RafLook() { applyTheme(); }
    void applyTheme();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return uiFont (h < 18 ? 11.0f : 12.5f); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
    juce::Font getPopupMenuFont() override { return uiFont (14.0f); }
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
};

//==============================================================================
struct Ticker { virtual ~Ticker() = default; virtual void tick() = 0; };

struct Ui
{
    RafProcessor& proc; Rack& rack; juce::Component* root = nullptr;
    juce::ListenerList<Ticker> tickers;
    int assign = -1;                                   // the source in assign mode
    void setAssign (int sourceId) { assign = assign == sourceId ? -1 : sourceId; if (root) root->repaint(); }
    bool compact = false; int selectedMod = -1;      // Compact panel; the modulator whose editor is open
    float sourceValue (int id) const;                  // current output of a macro or modulator
    void startSourceDrag (juce::Component&, int id);
    void error (const juce::String& title, const juce::String& msg);
    std::unique_ptr<juce::HostProvidedContextMenu> hostMenu (const juce::AudioProcessorParameter*) const;      // FL's own menu for that parameter; nullptr if the host does not support it
    std::function<void (HostedModule*)> embed;         // open/close a plugin's interface in the drawer
    std::function<void (Module*)> expand; int expanded = -1;      // open/close the large editor; id of the open one
    KeyGuard keys;                                     // keyboard: text fields, Space
};

// Knob / choice box / switch; also draws the modulation rings and connection dots
// Drag: set (Shift: fine), double-click: type a value, Alt + click: back to default, right-click: menu
class ParamControl : public juce::Component, public juce::DragAndDropTarget, private Ticker
{
public:
    ParamControl (Ui&, Node::Ptr, Param::Ptr);
    ~ParamControl() override;
    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hover = false; repaint(); }
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override  { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

    Node::Ptr node; Param::Ptr param;
    juce::PopupMenu buildMenu();                       // right-click menu: Raf's and FL's options together
    std::function<void (juce::PopupMenu&)> extendMenu; bool showName = true, valueRow = false;    // valueRow: a permanent value row under the name
    juce::Colour accent { col::text };

private:
    void tick() override; void paintKnob (juce::Graphics&, juce::Rectangle<float>, const std::vector<Connection*>&, float base, float live); int symmetric (const Connection&) const;
    bool modulatable() const { return node->id != kMacroNodeId && ! param->def.noMod; }
    std::vector<Connection*> connections() const;
    juce::Rectangle<float> dotArea (int i) const;
    void setCommitted (float n) { setAlt (0); param->setByUser (param->def.quantise (n)); ui.rack.commit(); repaint(); }
    Param* alt() const { return param->def.altId.isEmpty() ? nullptr : node->find (param->def.altId); } int altOn() const; void setAlt (int);      // which appended choice is active (1..), 0: none. Custom in the Shape list, the types of 2.7 in Drive
    void showMenu(); void showChoices(); void editText(); void placeEditor(); void addHostItems (juce::PopupMenu&); void openHostMenu (bool assignFirst);
    Ui& ui; enum Drag { none, value, amount } drag = none; Connection::Ptr dragConn; float startVal = 0, lastY = 0, acc = 0; bool moved = false, hover = false, dropHover = false;
    float shownBase = -1, shownLive = -1, shownMod = 0, wheelIdle = 0; int shownConns = -1, shownAssign = -1, shownSlot = -1, shownAlt = 0; juce::String shownText; std::unique_ptr<ValueBox> editor; Cached knob;
};

// Modulator/macro source: click = assign mode, drag = drop on a knob
class SourceHandle : public juce::Component, public juce::SettableTooltipClient
{
public:
    SourceHandle (Ui& u, int sourceId);
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    Ui& ui; int id; bool dragged = false;
};

// Small button defined by a drawing
// "LIVE": this part plays a faster engine than the one it is set to (Live mode)
void paintLiveTag (juce::Graphics&, juce::Rectangle<float>); constexpr int liveTagW = 28, liveTagH = 13;

struct IconButton : juce::Button
{
    enum Kind { power, close, link, prev, next, undo, redo, mute, solo, expand, delta, scope, pad, dynamic };
    IconButton (Kind k, const char* tip, juce::Colour on = col::text) : Button ({}), kind (k), onColour (on) { setTooltip (tr (tip)); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    Kind kind; juce::Colour onColour;
};

// Effect list with search
class EffectBrowser : public juce::Component, private juce::ListBoxModel
{
public:
    struct Item { bool header = false; juce::String text, type, path; juce::Colour colour; bool blocked = false; };
    EffectBrowser (std::function<void (const Item&)> onPick, std::function<void()> onChooseFile);
    ~EffectBrowser() override { if (root != nullptr) HostKeys::keepSoon (*root); }
    juce::Component::SafePointer<juce::Component> root;      // Raf's UI: shortcuts return to it when the list closes
    void resized() override; void paint (juce::Graphics&) override;
    void parentHierarchyChanged() override;
    void mouseMove (const juce::MouseEvent& e) override { point (e); } void mouseEnter (const juce::MouseEvent& e) override { point (e); } void mouseExit (const juce::MouseEvent& e) override { point (e); } void mouseDrag (const juce::MouseEvent& e) override { point (e); }
private:
    // The row under the mouse. The wheel moves the rows while the mouse stands still, so it is worked out again after every scroll
    juce::Point<int> mouseAt { -1, -1 }; int hot = -1; void point (const juce::MouseEvent&); void track(); void listWasScrolled() override { track(); }
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { pick (row); }
    void returnKeyPressed (int row) override { pick (row); }
    void filter(); void pick (int row); void build();
    std::vector<Item> all, shown; juce::TextEditor search; juce::ListBox list; juce::TextButton file, refresh;
    std::function<void (const Item&)> onPick; std::function<void()> onFile;
};

// The RAF wordmark: a single-colour alpha mask, painted white or dark depending on the theme
struct Logo { Cached im; void draw (juce::Graphics&, juce::Rectangle<int>); };
