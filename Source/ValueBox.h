#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

// Keyboard rules (Windows):
//  * With a text field in Raf focused all keys go only there; the host sees none of them.
//  * With the focus in Raf but not in a text field, Space goes to the host's transport window. Keys such as Ctrl+Z, Esc and S belong to Raf.
//  * When a text field closes the focus stays in Raf. If the user moved to another window the focus is left alone.
namespace HostKeys
{
    // The window that turns Space into playback. In FL Studio it is the main form: the windows around the plugin ignore Space.
    // Outside FL it is the plugin's top parent window (the target JUCE uses as well). Parameter and result are HWNDs
    void* transport (void* view);

    // A text field closed: if the Windows focus is still in Raf, shortcuts go back to Raf's UI
    void keep (juce::Component& raf);
    void keepSoon (juce::Component& raf);                       // after the current click or deletion is over
}

// Keyboard guard: one per UI. All Raf instances in a process share a single message hook;
// the hook works on the UI thread only and is removed with the last UI
class KeyGuard
{
public:
    KeyGuard();
    ~KeyGuard();

    void begin (juce::Component& box, std::function<void()> clickedOutside);      // a value box opened
    void end();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    JUCE_DECLARE_NON_COPYABLE (KeyGuard)
};

// The value box that opens over a knob. Enter confirms; Esc, a click outside and losing the focus cancel
class ValueBox : public juce::TextEditor
{
public:
    ValueBox (KeyGuard&, const juce::String& current);
    ~ValueBox() override;

    void open();                                                // after it is added to the screen
    std::function<bool (const juce::String&)> isValid;          // while typing: the frame changes colour when the text cannot be read
    std::function<void (bool accepted)> onClose;                // called exactly once

    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool) override { return true; }       // keys do not leave the box
    void focusLost (FocusChangeType) override;

private:
    void close (bool accepted, bool now);                       // now: the focus returns to the UI at once, otherwise when the current click ends

    KeyGuard& keys;
    bool closed = false;
};
