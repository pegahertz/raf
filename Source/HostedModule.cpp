#include "HostedModule.h"
#include "Theme.h"
#include "ValueBox.h"

#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

//============================================================================== PluginHost
juce::File PluginHost::dataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Raf");
}

static bool processAlive (juce::uint32 pid)
{
   #if JUCE_WINDOWS
    if (HANDLE h = OpenProcess (SYNCHRONIZE, FALSE, pid)) { const bool alive = WaitForSingleObject (h, 0) == WAIT_TIMEOUT; CloseHandle (h); return alive; }
    return false;
   #else
    juce::ignoreUnused (pid); return false;
   #endif
}

PluginHost::PluginHost()
{
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    auto dir = dataFolder(); dir.createDirectory();
    blockedFile = dir.getChildFile ("blocked.txt");
   #if JUCE_WINDOWS
    const auto pid = (juce::uint32) GetCurrentProcessId();
   #else
    const juce::uint32 pid = 1;
   #endif
    guardFile = dir.getChildFile ("loading_" + juce::String (pid) + ".txt");

    blockedFile.readLines (blocked); blocked.removeEmptyStrings();
    for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "loading_*.txt"))
    {
        const auto other = (juce::uint32) f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("_", false, false).getLargeIntValue();
        if (other != pid && processAlive (other)) continue;
        blocked.addIfNotAlreadyThere (f.loadFileAsString().trim(), true); f.deleteFile();
    }
    blocked.removeEmptyStrings(); saveBlocked();
}

void PluginHost::saveBlocked()
{
    if (blocked.isEmpty()) blockedFile.deleteFile(); else blockedFile.replaceWithText (blocked.joinIntoString ("\n"));
}

void PluginHost::unblock (const juce::String& p)   { if (blocked.contains (p, true)) { blocked.removeString (p, true); saveBlocked(); } }
void PluginHost::beginLoad (const juce::String& p) { guardFile.replaceWithText (p); }
void PluginHost::endLoad()                         { guardFile.deleteFile(); }

const std::vector<PluginHost::Entry>& PluginHost::entries() { if (! listed && ! loadCache()) refresh(); return list; }

static juce::File cacheFile() { return PluginHost::dataFolder().getChildFile ("plugins.json"); }

bool PluginHost::loadCache()
{
    const auto v = juce::JSON::parse (cacheFile().loadFileAsString()); if ((int) v["version"] != 1) return false; auto* a = v["plugins"].getArray(); if (a == nullptr) return false;
    list.clear(); for (auto& e : *a) list.push_back ({ e["name"].toString(), e["vendor"].toString(), e["path"].toString() }); return listed = true;
}

void PluginHost::refresh()
{
    list.clear(); listed = true;
    auto* fmt = formats.getFormat (0); const auto roots = fmt->getDefaultLocationsToSearch();
    for (auto& path : fmt->searchPathsForPlugins (roots, true, true))
    {
        const juce::File f (path); Entry e { f.getFileNameWithoutExtension(), {}, path };
        if (e.name == "Raf") continue;
        for (int i = 0; i < roots.getNumPaths(); ++i)
            if (f.isAChildOf (roots[i])) { const auto rel = f.getRelativePathFrom (roots[i]).replaceCharacter ('\\', '/'); if (rel.containsChar ('/')) e.vendor = rel.upToFirstOccurrenceOf ("/", false, false); }
        list.push_back (e);
    }
    std::sort (list.begin(), list.end(), [] (auto& a, auto& b) { const int c = a.vendor.compareIgnoreCase (b.vendor); return c != 0 ? c < 0 : a.name.compareIgnoreCase (b.name) < 0; });
    juce::Array<juce::var> a; for (auto& e : list) { auto* o = new juce::DynamicObject(); o->setProperty ("name", e.name); o->setProperty ("vendor", e.vendor); o->setProperty ("path", e.path); a.add (juce::var (o)); }
    auto* root = new juce::DynamicObject(); root->setProperty ("version", 1); root->setProperty ("plugins", a); cacheFile().replaceWithText (juce::JSON::toString (juce::var (root)));
}

//============================================================================== window + keyboard
#if JUCE_WINDOWS
// While a hosted plugin window has the focus, sends Space on to FL's transport window (except in text fields). The hook is set
// on the UI thread only and lives only while at least one plugin window is open. Raf's own window: KeyGuard
namespace SpaceForward
{
    static HHOOK hook = nullptr; struct Entry { HWND first, raf; bool children; }; static std::vector<Entry> windows;   // {window, Raf's window, child windows only}

    static bool isTextField (HWND h)
    {
        wchar_t cls[128] {}; GetClassNameW (h, cls, 127); if (juce::String (cls).containsIgnoreCase ("edit")) return true;
        GUITHREADINFO gi {}; gi.cbSize = sizeof (gi); return GetGUIThreadInfo (GetCurrentThreadId(), &gi) && gi.hwndCaret != nullptr;
    }
    static LRESULT CALLBACK proc (int code, WPARAM removed, LPARAM lp)
    {
        auto* msg = reinterpret_cast<MSG*> (lp);
        if (code == HC_ACTION && removed == PM_REMOVE && (msg->message == WM_KEYDOWN || msg->message == WM_KEYUP) && msg->wParam == VK_SPACE
             && GetKeyState (VK_CONTROL) >= 0 && GetKeyState (VK_MENU) >= 0)
        {
            const HWND root = GetAncestor (msg->hwnd, GA_ROOT);
            for (auto& w : windows) if ((w.children ? IsChild (w.first, msg->hwnd) != 0 : w.first == root) && IsWindow (w.raf) && ! isTextField (msg->hwnd))
            { const HWND to = (HWND) HostKeys::transport (w.raf); if (to == nullptr) break; PostMessageW (to, msg->message, msg->wParam, msg->lParam); msg->message = WM_NULL; break; }
        }
        return CallNextHookEx (hook, code, removed, lp);
    }
    static void add (HWND w, HWND raf, bool children = false)
    {
        windows.push_back ({ w, raf, children });
        if (hook == nullptr) hook = SetWindowsHookExW (WH_GETMESSAGE, proc, nullptr, GetCurrentThreadId());
    }
    static void remove (HWND w, bool children = false)
    {
        windows.erase (std::remove_if (windows.begin(), windows.end(), [=] (auto& p) { return p.first == w && p.children == children; }), windows.end());
        if (windows.empty() && hook != nullptr) { UnhookWindowsHookEx (hook); hook = nullptr; }
    }
}
#endif

#if JUCE_WINDOWS
// Gives activation and keyboard focus back to FL when a plugin window closes. Only if that window (or one opened from it) is active: if the user is in another program, leave it alone
namespace HandBack
{
    static HWND view (juce::Component* c) { auto* p = c != nullptr ? c->getPeer() : nullptr; return p != nullptr ? (HWND) p->getNativeHandle() : nullptr; }
    static HWND root (juce::Component* c) { const HWND v = view (c); return v != nullptr ? GetAncestor (v, GA_ROOT) : nullptr; }
    static bool belongs (HWND h, HWND window) { for (int i = 0; h != nullptr && i < 16; ++i) { h = GetAncestor (h, GA_ROOT); if (h == window) return true; h = GetWindow (h, GW_OWNER); } return false; }
    static void give (HWND from, juce::Component* owner)
    {
        const HWND r = root (owner), v = view (owner); if (from == nullptr || r == nullptr || r == from || ! IsWindow (r) || ! IsWindowVisible (r)) return; if (! belongs (GetForegroundWindow(), from) && ! belongs (GetActiveWindow(), from)) return;
        if (GetWindowThreadProcessId (r, nullptr) == GetCurrentThreadId()) SetActiveWindow (r); SetForegroundWindow (r); if (IsWindowEnabled (r)) SetFocus (v);
    }
}
#endif

struct HostedModule::Window : juce::DocumentWindow
{
    HostedModule& m; void* native = nullptr; juce::Component::SafePointer<juce::Component> host;
    Window (HostedModule& mod, juce::Component* owner)
        : DocumentWindow ("Raf - " + mod.name, activeTheme.bg, closeButton | minimiseButton, false), m (mod), host (owner)
    {
        setUsingNativeTitleBar (true);
        auto* ed = m.makeEditor().release();
        const bool canResize = ed->isResizable();
        setContentOwned (ed, true); setResizable (canResize, false);
        if (owner != nullptr) setAssociatedComponent (owner);      // Stays in front of FL, behind other applications
        addToDesktop();
        if (owner != nullptr) { const auto b = owner->getScreenBounds(); setTopLeftPosition (juce::jmax (20, b.getCentreX() - getWidth() / 2), juce::jmax (40, b.getCentreY() - getHeight() / 2)); }
        else centreWithSize (getWidth(), getHeight());
        setVisible (true); toFront (true);
       #if JUCE_WINDOWS
        native = getWindowHandle(); follow();
        if (owner != nullptr) if (auto* peer = owner->getPeer()) SpaceForward::add ((HWND) native, (HWND) peer->getNativeHandle());
       #endif
    }
    ~Window() override
    {
       #if JUCE_WINDOWS
        HandBack::give ((HWND) native, host); SpaceForward::remove ((HWND) native);      // BEFORE the window is destroyed: otherwise Windows brings the next program to the front
       #endif
        m.stateDirty = true; clearContentComponent();
    }
    // The owner is always FL's current top window: stays in front of it and minimises with it
    void follow()
    {
       #if JUCE_WINDOWS
        const HWND r = HandBack::root (host), w = (HWND) native; if (r != nullptr && w != nullptr && r != w && GetWindow (w, GW_OWNER) != r) SetWindowLongPtrW (w, GWLP_HWNDPARENT, (LONG_PTR) r);
       #endif
    }
    void closeButtonPressed() override { juce::Component::SafePointer<Window> self (this); juce::MessageManager::callAsync ([self] { if (self != nullptr) self->m.closeWindow(); }); }
};

//============================================================================== HostedModule
HostedModule::HostedModule() { type = "vst3"; }

HostedModule::~HostedModule()
{
    window.reset(); closeEmbed();
    // The knobs hold functions that point at the plugin's own parameters. A knob that something else still holds must not reach into the deleted plugin
    *alive = false; params.clear();
    if (inst != nullptr) { inst->removeListener (this); for (auto* p : inst->getParameters()) p->removeListener (this); inst->releaseResources(); inst.reset(); }
}

std::vector<juce::PluginDescription> HostedModule::describe (const juce::String& wanted, juce::String& error)
{
    juce::SharedResourcePointer<PluginHost> host; juce::OwnedArray<juce::PluginDescription> found; const auto path = host->locate (wanted, error); if (path.isEmpty()) return {};
    host->beginLoad (path); ++host->opened; host->formats.getFormat (0)->findAllTypesForFile (found, path); host->endLoad();
    std::vector<juce::PluginDescription> r; for (auto* d : found) r.push_back (*d);
    if (r.empty()) error = "No loadable VST3 found in this file.";
    return r;
}

juce::String HostedModule::load (const juce::PluginDescription& d, double sr, bool ignoreBlock)
{
    juce::SharedResourcePointer<PluginHost> host;
    desc = d; name = d.name; error = {};

    if (! ignoreBlock && host->isBlocked (d.fileOrIdentifier))
        return error = "Crashed while loading last time";

    // The path comes from a patch or a project, i.e. possibly from a stranger. If it is not in a standard folder, or the file was moved, the installed plugin of the same name is taken
    auto use = d; use.fileOrIdentifier = host->locate (d.fileOrIdentifier, error); if (use.fileOrIdentifier.isEmpty()) return error;
    if (! ignoreBlock && host->isBlocked (use.fileOrIdentifier)) return error = "Crashed while loading last time";

    host->beginLoad (use.fileOrIdentifier); ++host->opened;
    juce::String err; auto p = host->formats.createPluginInstance (use, sr, kMaxBlock, err);
    if (p == nullptr) { host->endLoad(); return error = err.isEmpty() ? "Could not open plugin" : err; }

    // Main input/output should be stereo; if not possible the plugin's own layout is used
    auto layout = p->getBusesLayout();
    if (layout.inputBuses.size() > 0)  layout.inputBuses.getReference (0)  = juce::AudioChannelSet::stereo();
    if (layout.outputBuses.size() > 0) layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    p->setBusesLayout (layout);

    *alive = false; alive = std::make_shared<std::atomic<bool>> (true); params.clear(); numDriven = 0; anyOwed = false; inst = std::move (p); desc = use; inst->setPlayHead (&playHead); inst->addListener (this);
    const auto& ps = inst->getParameters(); isDriven = std::make_unique<std::atomic<bool>[]> ((size_t) ps.size() + 1); inGesture = std::make_unique<std::atomic<bool>[]> ((size_t) ps.size() + 1); owed = std::make_unique<std::atomic<bool>[]> ((size_t) ps.size() + 1);
    int shown = 0;
    for (int i = 0; i < ps.size(); ++i)
    {
        auto* q = ps[i]; ParamDef pd; pd.name = q->getName (40); pd.def = q->getDefaultValue();
        if (auto* h = dynamic_cast<juce::HostedAudioProcessorParameter*> (q)) pd.id = h->getParameterID(); else pd.id = juce::String (i);
        pd.textFn = [q, there = alive] (float v) { if (! *there) return juce::String (v, 2); auto t = q->getText (v, 24).trim(); const auto u = q->getLabel(); return u.isEmpty() || t.endsWithIgnoreCase (u) ? t : t + " " + u; };
        auto* np = new Param (pd); np->base = q->getValue(); np->live = q->getValue();
        const bool usable = q->isAutomatable() && ! pd.name.containsIgnoreCase ("bypass") && ! pd.name.startsWithIgnoreCase ("MIDI CC") && pd.name.isNotEmpty();
        np->exposed = usable && shown < 8; if (np->exposed) ++shown;
        np->onBaseChanged = [this, i, q, there = alive] (float v) { if (! *there) return; stateDirty = true; if (! isDriven[(size_t) i]) q->setValueNotifyingHost (v); };
        params.add (np); q->addListener (this);
    }
    mixIndex = params.size(); mixCur = 1; params.add (new Param (P::pct ("raf_mix", "Mix", 1)));
    prepare (sr, kMaxBlock);
    host->endLoad(); host->unblock (use.fileOrIdentifier);
    return {};
}

void HostedModule::prepare (double sr, int maxBlock)
{
    if (inst == nullptr) return;
    inst->releaseResources();
    inst->setRateAndBufferSizeDetails (sr, maxBlock); inst->prepareToPlay (sr, maxBlock);
    numIn = inst->getTotalNumInputChannels(); numOut = inst->getTotalNumOutputChannels();
    mainIn = inst->getMainBusNumInputChannels(); mainOut = inst->getMainBusNumOutputChannels();
    scratch.setSize (juce::jmax (2, numIn, numOut), maxBlock); scratch.clear(); midi.ensureSize (4096);
}

void HostedModule::process (float* l, float* r, int n, const ChunkInfo& ci)
{
    skipped = inst != nullptr; if (inst == nullptr || inst->isSuspended()) return;
    const juce::ScopedTryLock sl (inst->getCallbackLock()); if (! sl.isLocked()) return; skipped = false;

    juce::AudioBuffer<float> b (scratch.getArrayOfWritePointers(), scratch.getNumChannels(), n); b.clear();
    if (mainIn == 1) { b.addFrom (0, 0, l, n, 0.5f); b.addFrom (0, 0, r, n, 0.5f); }
    else if (mainIn >= 2) { b.copyFrom (0, 0, l, n); b.copyFrom (1, 0, r, n); }
    if (ci.sideL != nullptr && numIn > mainIn) { b.copyFrom (mainIn, 0, ci.sideL, n); if (numIn > mainIn + 1) b.copyFrom (mainIn + 1, 0, ci.sideR, n); }

    if (ci.position != nullptr)
    {
        playHead.info = *ci.position;
        if (ci.playing)
        {
            playHead.info.setPpqPosition (ci.ppq);
            if (auto t = ci.position->getTimeInSamples()) playHead.info.setTimeInSamples (*t + ci.offset);
            if (auto t = ci.position->getTimeInSeconds()) playHead.info.setTimeInSeconds (*t + ci.offset / ci.sampleRate);
        }
    }
    midi.clear(); if (ci.midi != nullptr) midi.addEvents (*ci.midi, ci.offset, n, -ci.offset);
    inst->processBlock (b, midi);
    if (mainOut >= 1) { std::copy (b.getReadPointer (0), b.getReadPointer (0) + n, l); const float* s = b.getReadPointer (mainOut >= 2 ? 1 : 0); std::copy (s, s + n, r); }
}

void HostedModule::automate (int p, float v)
{
    auto* q = params.getObjectPointerUnchecked (p); if (std::abs (q->base.load (std::memory_order_relaxed) - v) < 1.0e-6f) return; q->base.store (v);
    if (p == mixIndex || inst == nullptr) return; stateDirty = true; if (isDriven[(size_t) p]) return; q->live.store (v); if (! send (p, v)) { owed[(size_t) p] = true; anyOwed = true; }
}

// The plugin's settings may be loading on the message thread at this moment. The audio thread does not wait for that: the value goes out with a later chunk
bool HostedModule::send (int p, float v)
{
    const juce::ScopedTryLock sl (inst->getCallbackLock()); if (! sl.isLocked()) return false; inst->getParameters().getUnchecked (p)->setValue (v); return true;
}
void HostedModule::sendOwed()
{
    if (inst == nullptr || ! anyOwed.exchange (false)) return;
    for (int p = 0; p < mixIndex; ++p) if (owed[(size_t) p].exchange (false) && ! isDriven[(size_t) p] && ! send (p, params.getObjectPointerUnchecked (p)->base.load())) { owed[(size_t) p] = true; anyOwed = true; return; }
}

void HostedModule::beginMod (float dt)
{
    modDt = dt; sinceSend += dt; sendNow = sinceSend >= 0.01f; if (sendNow) sinceSend = 0;
    for (int i = 0; i < numDriven; ++i) driven[(size_t) i].seen = false;
}

void HostedModule::modulate (int p, float target)
{
    if (inst == nullptr) return;
    Driven* d = nullptr; for (int i = 0; i < numDriven; ++i) if (driven[(size_t) i].param == p) { d = &driven[(size_t) i]; break; }
    if (d == nullptr) { if (numDriven >= kMaxDriven) return; d = &driven[(size_t) numDriven++]; *d = { p, target, -1.0f, false }; isDriven[(size_t) p] = true; }
    d->seen = true; d->z += (target - d->z) * (1 - std::exp (-modDt / 0.012f));
    if (sendNow && std::abs (d->z - d->sent) > 1.0e-4f && send (p, d->z)) d->sent = d->z;
    params.getObjectPointerUnchecked (p)->live.store (d->z);
}

void HostedModule::endMod()
{
    for (int i = numDriven; --i >= 0;)
    {
        auto& d = driven[(size_t) i]; if (d.seen) continue;
        // The connection was removed: put the control back where the user set it
        if (! send (d.param, params.getObjectPointerUnchecked (d.param)->base.load())) continue; isDriven[(size_t) d.param] = false; d = driven[(size_t) --numDriven];
    }
}

void HostedModule::parameterValueChanged (int i, float v)
{
    // The echo of the modulation must not spoil the base value: on a modulated control accept only manual moves
    if (! juce::MessageManager::existsAndIsCurrentThread() || ! juce::isPositiveAndBelow (i, mixIndex)) return;
    if (isDriven[(size_t) i] && ! inGesture[(size_t) i]) return;
    auto* p = params.getObjectPointerUnchecked (i); p->base = v; if (! isDriven[(size_t) i]) p->live = v;
    stateDirty = true; if (learning || (! p->exposed && inGesture[(size_t) i])) lastTouched = i; if (p->onHost) p->onHost (v);
}
void HostedModule::parameterGestureChanged (int i, bool s)
{
    if (! juce::isPositiveAndBelow (i, mixIndex)) return; inGesture[(size_t) i] = s;
    if (juce::MessageManager::existsAndIsCurrentThread()) if (auto* p = params.getObjectPointerUnchecked (i); p->onHostGesture) p->onHostGesture (s);
}
void HostedModule::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) { if (d.latencyChanged) latencyDirty = true; stateDirty = true; }

//============================================================================== state
void HostedModule::saveTo (juce::ValueTree& t, bool allowCached)
{
    if (inst == nullptr) { if (savedTree.isValid()) { const auto id0 = t["id"], bp = t["bypass"], co = t["collapsed"]; t.copyPropertiesAndChildrenFrom (savedTree, nullptr); t.setProperty ("id", id0, nullptr); t.setProperty ("bypass", bp, nullptr); t.setProperty ("collapsed", co, nullptr); } return; }
    if (const bool dirty = stateDirty.exchange (false); ! allowCached || dirty || cachedState.isEmpty()) { juce::MemoryBlock mb; inst->getStateInformation (mb); cachedState = mb.toBase64Encoding(); }
    if (auto x = desc.createXml()) { auto d = juce::ValueTree ("DESC"); d.setProperty ("xml", x->toString (juce::XmlElement::TextFormat().singleLine()), nullptr); t.appendChild (d, nullptr); }
    t.setProperty ("state", cachedState, nullptr);
    juce::StringArray ex; for (auto* p : params) if (p->exposed) ex.add (p->def.id);
    t.setProperty ("mix", params.getObjectPointerUnchecked (mixIndex)->base.load(), nullptr);
    t.setProperty ("exposed", ex.joinIntoString (","), nullptr);
    // Base values of modulated controls: the plugin's own state holds the value of the moment
    for (int i = 0; i < params.size(); ++i) if (isDriven[(size_t) i]) { auto b = juce::ValueTree ("BASE"); b.setProperty ("id", params.getObjectPointerUnchecked (i)->def.id, nullptr); b.setProperty ("v", params.getObjectPointerUnchecked (i)->base.load(), nullptr); t.appendChild (b, nullptr); }
}

juce::PluginDescription HostedModule::descriptionFrom (const juce::ValueTree& t)
{
    juce::PluginDescription d; if (auto x = juce::parseXML (t.getChildWithName ("DESC")["xml"].toString())) d.loadFromXml (*x); return d;
}

bool HostedModule::sameStateAs (const juce::ValueTree& t) const { return ! stateDirty && t["state"].toString() == cachedState; }

void HostedModule::restoreFrom (const juce::ValueTree& t)
{
    savedTree = t.createCopy(); if (inst == nullptr) return;
    if (! sameStateAs (t)) { juce::MemoryBlock mb; if (mb.fromBase64Encoding (t["state"].toString()) && mb.getSize() > 0) { juce::SharedResourcePointer<PluginHost> host; host->beginLoad (desc.fileOrIdentifier); inst->setStateInformation (mb.getData(), (int) mb.getSize()); host->endLoad(); } }
    const auto& ps = inst->getParameters();
    for (int i = 0; i < mixIndex; ++i) { auto* p = params.getObjectPointerUnchecked (i); p->base = ps[i]->getValue(); p->live = p->base.load(); if (p->onHost) p->onHost (p->base); }
    params.getObjectPointerUnchecked (mixIndex)->setBase ((float) t.getProperty ("mix", 1.0f));
    for (auto c : t) if (c.hasType ("BASE")) if (auto* p = find (c["id"].toString())) p->setBase ((float) c["v"]);
    if (t.hasProperty ("exposed")) { const auto ex = juce::StringArray::fromTokens (t["exposed"].toString(), ",", ""); for (auto* p : params) p->exposed = ex.contains (p->def.id); params.getObjectPointerUnchecked (mixIndex)->exposed = true; }
    cachedState = t["state"].toString(); stateDirty = false;
}

void HostedModule::showWindow (juce::Component* owner)
{
    if (inst == nullptr) return;
    if (window != nullptr) { window->toFront (true); return; } closeEmbed();
    window = std::make_unique<Window> (*this, owner);
}
void HostedModule::closeWindow() { window.reset(); closeEmbed(); }
void HostedModule::followOwner() { if (window != nullptr) window->follow(); }

std::unique_ptr<juce::AudioProcessorEditor> HostedModule::makeEditor()
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (inst->hasEditor() ? inst->createEditorIfNeeded() : nullptr); if (ed == nullptr) ed = std::make_unique<juce::GenericAudioProcessorEditor> (*inst); return ed;
}

juce::Component* HostedModule::embedInto (juce::Component& parent)
{
    if (inst == nullptr) return nullptr; closeWindow(); embedded = makeEditor(); parent.addAndMakeVisible (*embedded);
   #if JUCE_WINDOWS
    if (auto* peer = parent.getPeer()) { const HWND h = (HWND) peer->getNativeHandle(); embedParent = h; SpaceForward::add (h, h, true); }
   #endif
    return embedded.get();
}
void HostedModule::closeEmbed()
{
    if (embedded == nullptr) return;
   #if JUCE_WINDOWS
    if (const HWND h = (HWND) embedParent; h != nullptr) { SpaceForward::remove (h, true); if (const HWND f = GetFocus(); f != nullptr && f != h && IsChild (h, f)) SetFocus (h); }      // the focus must not stay in a plugin window that is gone
   #endif
    embedParent = nullptr; stateDirty = true; embedded.reset();
}
