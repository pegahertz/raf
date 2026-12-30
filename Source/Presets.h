#pragma once
#include "Rack.h"

struct FactoryPreset { juce::String name, category, description; std::function<void (Rack&)> build; };
const std::vector<FactoryPreset>& getFactoryPresets();

// Header of a patch file. index >= 0: a factory patch built into Raf
struct PatchInfo { juce::File file; juce::String name, category, description; int index = -1; bool factory = false; };

// %APPDATA%/Raf/Patches/{Factory,User}/<kategori>/*.rafpatch  (XML: <RAFPATCH name category description><RAF .../></RAFPATCH>)
// Old Documents/Raf/Presets/*.raf files are listed too. Message thread only.
class PatchLibrary
{
public:
    static inline juce::File rootOverride;                                  // for the tests
    static juce::File root(), userFolder(), samples(), legacy();
    static const juce::StringArray& categories();                           // content categories
    static const juce::StringArray& filters();                              // All, Favorites, User + categories

    void refresh();                                                         // reads the disk again
    const std::vector<PatchInfo>& all() { if (! loaded) refresh(); return items; }
    std::vector<PatchInfo> filtered (const juce::String& filter, const juce::String& search);
    bool isFavorite (const PatchInfo& p) const { return favorites.contains (key (p)); }
    void setFavorite (const PatchInfo&, bool);
    static juce::String key (const PatchInfo&);

    juce::ValueTree tree (const PatchInfo&, juce::String& error);           // the RAF tree; moved sample files are looked up
    bool load (Rack&, const PatchInfo&, juce::String& error, std::function<void()> done = {});
    static void init (Rack&, std::function<void()> done = {});
    bool save (Rack&, const juce::String& name, const juce::String& category, const juce::String& description, bool copySamples, juce::String& error, PatchInfo* out = nullptr);
    static juce::File fileFor (const juce::String& name, const juce::String& category);
    bool rename (const PatchInfo&, const juce::String& newName, juce::String& error, PatchInfo* out = nullptr);
    bool remove (const PatchInfo&);                                         // to the recycle bin

    static juce::ValueTree factoryTree (int index);
    static int factoryIndex (const juce::String& name);
    static juce::StringArray missing (const Rack&);                         // samples and plugins that could not be found
    static bool usesSamples (const Rack&);
    static bool locate (Rack&, const juce::File&);                          // in place of the first missing sample

private:
    void writeFactory(); void saveFavorites(); static bool header (const juce::File&, PatchInfo&);
    std::vector<PatchInfo> items; juce::StringArray favorites; bool loaded = false;
};

struct Presets { static void loadFactory (Rack&, int index); };             // directly, without a fade (tests)
