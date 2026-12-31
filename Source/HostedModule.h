#pragma once
#include "Core.h"

// List of installed VST3s. Plugins are NOT SCANNED: only file names are read, and a plugin is
// loaded only when the user picks it. A single broken plugin cannot crash FL at startup.
class PluginHost
{
public:
    struct Entry { juce::String name, vendor, path; };

    PluginHost();

    const std::vector<Entry>& entries();        // from the plugins.json cache; lists the folders if there is none
    void refresh();                             // "Rescan": reads the folders again and writes the cache

    // Crash protection while loading: the path is written to disk first and deleted on success.
    // If the file is still there at the next start, that plugin is suspect.
    bool isBlocked (const juce::String& path) const { return blocked.contains (path, true); }
    void unblock (const juce::String& path);
    void beginLoad (const juce::String& path);
    void endLoad();

    // Only VST3s in the standard folders of this computer are ever handed to the loader (TrustedPath.cpp)
    bool isTrustedVst3Path (const juce::String& path) const;
    juce::String locate (const juce::String& path, juce::String& error);      // the file to load for a path of unknown origin; empty if there is none
    juce::StringArray vst3Folders() const;
    juce::StringArray testFolders; juce::String testKeeper; int opened = 0;      // for the tests: other folders, the one that counts as the administrator's, and how often a file reached the loader

    juce::AudioPluginFormatManager formats;
    static juce::File dataFolder();

private:
    std::vector<Entry> list; bool listed = false;
    juce::StringArray blocked;
    juce::File guardFile, blockedFile;
    void saveBlocked(); bool loadCache();
};

//==============================================================================
struct HostedModule : Module,
                      private juce::AudioProcessorParameter::Listener,
                      private juce::AudioProcessorListener
{
    using Ptr = juce::ReferenceCountedObjectPtr<HostedModule>;

    HostedModule();
    ~HostedModule() override;

    // Message thread. Empty text = success.
    static std::vector<juce::PluginDescription> describe (const juce::String& path, juce::String& error);
    juce::String load (const juce::PluginDescription&, double sampleRate, bool ignoreBlock);

    void prepare (double sampleRate, int maxBlock) override;
    void reset() override {}
    void process (float* l, float* r, int n, const ChunkInfo&) override;
    int  latency() const override { return inst != nullptr ? juce::jlimit (0, 1 << 17, inst->getLatencySamples()) : 0; }
    bool isHosted() const override { return true; }
    bool canHearSide() const override { return numIn > mainIn; }

    // Modulation (audio thread): smoothed and sent at ~100 Hz at most
    void beginMod (float dtSeconds);
    void modulate (int paramIndex, float target);
    void endMod();
    void sendOwed();                                    // values that could not go out because the plugin was busy (audio thread, every chunk)
    void automate (int paramIndex, float value);        // FL automation (audio thread)
    int  mixIndex = -1; float mixCur = 1;               // the Mix knob on the card comes after the plugin's own parameters

    void saveTo (juce::ValueTree&, bool allowCachedState);
    void restoreFrom (const juce::ValueTree&);          // state after loading
    static juce::PluginDescription descriptionFrom (const juce::ValueTree&);
    bool sameStateAs (const juce::ValueTree&) const;

    void showWindow (juce::Component* owner);
    void closeWindow();
    bool isWindowOpen() const { return window != nullptr; }
    void followOwner();                                 // renew the owner if Raf moved to another FL window
    juce::Component* embedInto (juce::Component& parent);     // puts its interface inside Raf (not open together with the pop-up)
    void closeEmbed();
    juce::Component* getEmbedded() const { return embedded.get(); }

    void setNonRealtime (bool b) { if (inst) inst->setNonRealtime (b); }
    bool skipped = false, wasSkipped = false;           // audio thread: the plugin was busy and did not play this part; the rack fills in the clean sound with the plugin's latency

    juce::PluginDescription desc;
    juce::String error;                                 // not empty: the plugin could not be loaded, its settings are kept
    juce::ValueTree savedTree;                          // raw data of a plugin that could not be loaded
    std::unique_ptr<juce::AudioPluginInstance> inst;
    std::atomic<int>  lastTouched { -1 };
    std::atomic<bool> learning { false };               // while on, the first parameter touched is captured
    std::atomic<bool> latencyDirty { false }, stateDirty { true };

private:
    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override;

    struct Driven { int param = -1; float z = 0, sent = -1; bool seen = false; };
    static constexpr int kMaxDriven = 64;
    std::array<Driven, kMaxDriven> driven; int numDriven = 0;
    float modDt = 0, sinceSend = 0; bool sendNow = false; bool send (int paramIndex, float value);
    std::unique_ptr<std::atomic<bool>[]> isDriven, inGesture, owed; std::atomic<bool> anyOwed { false };
    std::shared_ptr<std::atomic<bool>> alive { std::make_shared<std::atomic<bool>> (true) };      // held by the functions of the knobs, which can outlive the plugin

    struct PlayHead : juce::AudioPlayHead
    {
        PositionInfo info;
        juce::Optional<PositionInfo> getPosition() const override { return info; }
    } playHead;

    juce::AudioBuffer<float> scratch; juce::MidiBuffer midi;
    int numIn = 0, numOut = 0, mainIn = 0, mainOut = 0;
    juce::String cachedState;

    struct Window;
    std::unique_ptr<Window> window; std::unique_ptr<juce::AudioProcessorEditor> embedded; void* embedParent = nullptr;
    std::unique_ptr<juce::AudioProcessorEditor> makeEditor();
};
