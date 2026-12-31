// 2.7.1: which VST3 files may be loaded, the host's own bypass, a hosted plugin that is busy, and the length of the tail
#include "Bench.h"
#include "HostedModule.h"
#include "UiCommon.h"

namespace
{
void say (const String& s) { std::cout << "param " << s << std::endl; }
bool link (const char* kind, const File& at, const String& to) { ChildProcess c; return c.start ("cmd.exe /c mklink " + String (kind) + " \"" + at.getFullPathName() + "\" \"" + to + "\"") && c.waitForProcessToFinish (5000) && c.getExitCode() == 0; }

// Removes a test folder without ever stepping through a link
void removeAll (const File& f) { if (f.isDirectory() && (GetFileAttributesW (f.getFullPathName().toWideCharPointer()) & FILE_ATTRIBUTE_REPARSE_POINT) != 0) { RemoveDirectoryW (f.getFullPathName().toWideCharPointer()); return; } if (f.isDirectory()) for (auto& c : f.findChildFiles (File::findFilesAndDirectories, false)) removeAll (c); f.deleteFile(); }

String patchWith (const String& path, const String& name)
{
    PluginDescription d; d.name = name; d.pluginFormatName = "VST3"; d.fileOrIdentifier = path; ValueTree t ("RAF"), lane ("LANE"), m ("MODULE"), desc ("DESC"); t.setProperty ("version", kStateVersion, nullptr); desc.setProperty ("xml", d.createXml()->toString (XmlElement::TextFormat().singleLine()), nullptr);
    m.setProperty ("type", "vst3", nullptr); m.setProperty ("id", 150, nullptr); m.setProperty ("state", "3.abc", nullptr); m.appendChild (desc, nullptr); lane.appendChild (m, nullptr); t.appendChild (lane, nullptr); XmlElement x ("RAFPATCH"); x.setAttribute ("name", "Test"); x.addChildElement (t.createXml().release()); return x.toString();
}

// Two channels through processBlock or processBlockBypassed, allocations counted
void block (RafProcessor& p, Sig& s, int from, int n, bool bypass)
{
    AudioBuffer<float> b (p.getTotalNumInputChannels(), n); b.clear(); for (int i = 0; i < n; ++i) { b.setSample (0, i, s.l[(size_t) (from + i)]); if (p.getMainBusNumInputChannels() > 1) b.setSample (1, i, s.r[(size_t) (from + i)]); } MidiBuffer m; m.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);
    countAllocs = true; if (bypass) p.processBlockBypassed (b, m); else p.processBlock (b, m); countAllocs = false; if (bypass) check (m.isEmpty(), "no MIDI comes out"); for (int i = 0; i < n; ++i) { s.l[(size_t) (from + i)] = b.getSample (0, i); if (p.getMainBusNumInputChannels() > 1) s.r[(size_t) (from + i)] = b.getSample (1, i); }
}
Sig play (RafProcessor& p, Sig s, std::function<bool (int)> bypass, int size = 256) { for (int i = 0; i + size <= s.size(); i += size) block (p, s, i, size, bypass (i)); return s; }

// A hosted plugin that exists only here: 500 samples of latency, twice as loud
struct Fake : AudioPluginInstance
{
    DelayComp d; Fake() : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo())) { d.setLength (500); setLatencySamples (500); }
    const String getName() const override { return "Fake"; } void prepareToPlay (double, int) override {} void releaseResources() override {} double getTailLengthSeconds() const override { return 0; } bool acceptsMidi() const override { return false; } bool producesMidi() const override { return false; }
    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override { d.process (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples()); b.applyGain (2.0f); }
    AudioProcessorEditor* createEditor() override { return nullptr; } bool hasEditor() const override { return false; } int getNumPrograms() override { return 1; } int getCurrentProgram() override { return 0; } void setCurrentProgram (int) override {} const String getProgramName (int) override { return {}; } void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override {} void setStateInformation (const void*, int) override {} void fillInPluginDescription (PluginDescription& p) const override { p.name = "Fake"; }
};
}

//============================================================================== which files may be loaded
void trust()
{
    SharedResourcePointer<PluginHost> host; const auto base = File::getSpecialLocation (File::tempDirectory).getChildFile ("raf-trust-" + String (Time::getHighResolutionTicks())); auto at = [&] (const String& p) { return base.getChildFile (p); }; auto put = [&] (const String& p) { auto f = at (p); f.getParentDirectory().createDirectory(); f.replaceWithText ("not a plugin"); return f.getFullPathName(); };

    // The real folders of this computer: a file elsewhere, a network path, "..", wrong names
    const auto evil = put ("elsewhere/evil.vst3"), common = File::getSpecialLocation (File::windowsProgramFilesCommon).getFullPathName() + "\\VST3"; at ("elsewhere/bundle.vst3/Contents/x86_64-win").createDirectory(); put ("elsewhere/bundle.vst3/Contents/x86_64-win/bundle.vst3");
    const StringArray bad { evil, at ("elsewhere/bundle.vst3").getFullPathName(), "\\\\192.0.2.1\\share\\evil.vst3", "\\\\127.0.0.1\\share\\evil.vst3", "//192.0.2.1/share/evil.vst3", "\\\\?\\UNC\\192.0.2.1\\share\\evil.vst3", "\\\\?\\" + evil, "\\\\.\\C:\\evil.vst3", common + "\\..\\..\\evil.vst3", common + "/../evil.vst3", common + "\\...\\evil.vst3", common + "\\.. \\evil.vst3", "..\\evil.vst3", "evil.vst3", "C:evil.vst3", "\\evil.vst3", common + "\\evil.vst3:stream.vst3", common + "\\evil.dll", common + "\\evil.vst3.", common + "X\\evil.vst3", common, "", "C:\\" };
    for (auto& path : bad)
    {
        const int before = host->opened; const auto t0 = Time::getMillisecondCounterHiRes(); check (! host->isTrustedVst3Path (path), "refused: " + path); String err; const bool none = HostedModule::describe (path, err).empty();
        PluginDescription d; d.name = "evil"; d.pluginFormatName = "VST3"; d.fileOrIdentifier = path; HostedModule::Ptr h = new HostedModule(); const auto why = h->load (d, 48000, true); const double ms = Time::getMillisecondCounterHiRes() - t0;
        check (none && err.isNotEmpty() && why.isNotEmpty() && h->inst == nullptr && host->opened == before, "never reaches the loader: " + path + " (" + why + ")"); check (ms < 1000, "no attempt to reach another computer: " + path + " " + String (ms, 0) + " ms");
    }

    // The whole way: a .rafpatch file, as a stranger would send it
    PatchLibrary lib; for (auto& path : { evil, String ("\\\\127.0.0.1\\share\\evil.vst3"), common + "\\..\\..\\evil.vst3" })
    {
        const auto f = at ("evil.rafpatch"); f.replaceWithText (patchWith (path, "evil")); PatchInfo info; info.file = f; info.name = "evil"; String err; auto p = make(); const int before = host->opened; const bool ok = lib.load (p->rack, info, err); p->rack.flushSwitch(); auto& l = p->rack.lane (0).modules; auto* h = l.size() == 1 ? dynamic_cast<HostedModule*> (l[0].get()) : nullptr;
        check (ok && h != nullptr && h->inst == nullptr && h->error.startsWith ("Blocked"), "patch with " + path + ": " + (h != nullptr ? h->error : err)); const auto y = run (*p, testSignal (4800), { 256 }); if (h != nullptr) p->rack.retryHosted (h->id); check (finite (y) && host->opened == before, "the rack plays on, Retry does not load it either");
        MemoryBlock mb; p->getStateInformation (mb); auto q = make(); q->setStateInformation (mb.getData(), (int) mb.getSize()); check (q->rack.lane (0).modules.size() == 1 && host->opened == before, "the same in a saved project");
    }

    // Links, in folders of our own: "keep" stands for the administrator's folder, "user" for the one anybody can write to
    put ("keep/Good.vst3"); put ("user/Mine.vst3"); put ("keep/Vendor/Deep.vst3"); put ("keep/Bundle.vst3/Contents/x86_64-win/Bundle.vst3"); put ("disk/Moved.vst3"); put ("keep/Trick.vst3/Contents/moduleinfo.json"); host->testKeeper = at ("keep").getFullPathName(); host->testFolders = { host->testKeeper, at ("user").getFullPathName() };
    auto ok = [&] (const String& p) { return host->isTrustedVst3Path (at (p).getFullPathName()); };
    check (ok ("keep/Good.vst3") && ok ("user/Mine.vst3") && ok ("keep/Vendor/Deep.vst3") && ok ("keep/Bundle.vst3"), "plain files in the standard folders"); check (host->isTrustedVst3Path (at ("keep/Good.vst3").getFullPathName().toUpperCase()), "upper case"); check (! ok ("keep/Missing.vst3") && ! ok ("disk/Moved.vst3"), "missing or elsewhere");
    const bool made = link ("/J", at ("keep/Linked"), at ("disk").getFullPathName()) && link ("/J", at ("user/Linked"), at ("disk").getFullPathName()) && link ("/J", at ("user/Back"), at ("keep/Vendor").getFullPathName()) && link ("/J", at ("disk/Again"), at ("elsewhere").getFullPathName()) && link ("/J", at ("keep/Loop"), at ("keep/Loop").getFullPathName()) && link ("/J", at ("user/Fake.vst3"), at ("elsewhere/bundle.vst3").getFullPathName());
    at ("user/Half.vst3/Contents").createDirectory(); const bool inner = link ("/J", at ("user/Half.vst3/Contents/x86_64-win"), at ("elsewhere/bundle.vst3/Contents/x86_64-win").getFullPathName()); check (made && inner, "links created");
    check (ok ("keep/Linked/Moved.vst3"), "a link in the administrator's folder to a disk of this computer"); check (! ok ("user/Linked/Moved.vst3"), "a link in the user's folder to elsewhere"); check (ok ("user/Back/Deep.vst3"), "a link that ends in a standard folder"); check (! ok ("keep/Linked/Again/evil.vst3"), "a second link outside the administrator's folder"); check (! ok ("keep/Loop/x.vst3"), "a loop ends"); check (! ok ("user/Fake.vst3") && ! ok ("user/Half.vst3"), "a link in place of a bundle or inside one");
    // Symbolic links to another computer need the administrator or developer mode, so they are tested where that is possible
    if (link ("/D", at ("keep/Net"), "\\\\192.0.2.1\\share")) { const auto t0 = Time::getMillisecondCounterHiRes(); check (! ok ("keep/Net/evil.vst3"), "a link to another computer"); check (Time::getMillisecondCounterHiRes() - t0 < 1000, "it is read, not followed"); } else say ("symbolic links cannot be created here: the link to another computer is not tested");
    if (link ("/D", at ("keep/Relative"), "..\\disk")) { check (ok ("keep/Relative/Moved.vst3"), "a relative link"); if (link ("/D", at ("user/Relative"), "..\\elsewhere")) check (! ok ("user/Relative/evil.vst3"), "a relative link in the user's folder"); }
    // The whole standard folder may have been moved to another drive
    removeAll (at ("keep/Loop")); const bool moved = at ("keep").moveFileTo (at ("moved")) && link ("/J", at ("keep"), at ("moved").getFullPathName()); check (moved && ok ("keep/Good.vst3") && ok ("keep/Linked/Moved.vst3"), "a standard folder that is itself a link");
    host->testFolders.clear(); host->testKeeper = {}; removeAll (base); check (! base.exists(), "test files removed");

    int there = 0, refused = 0; for (auto& e : host->entries()) { if (! File (e.path).exists()) continue; ++there; if (! host->isTrustedVst3Path (e.path)) { ++refused; say ("refused on this computer: " + e.path); } } say ("installed VST3s: " + String (there) + ", refused " + String (refused)); check (refused == 0, "every installed plugin can still be loaded");
}

// With an installed VST3: a copy in another folder is not loaded, the installed one takes its place
void trustHosted (const String& name)
{
    SharedResourcePointer<PluginHost> host; for (auto& x : host->entries()) if (x.name.equalsIgnoreCase (name))
    {
        String err; auto d = HostedModule::describe (x.path, err); if (d.empty()) { check (false, err); return; } const auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("raf-trust-" + String (Time::getHighResolutionTicks())); dir.createDirectory(); const File from (x.path);
        for (auto& as : { name, String ("Unknown Stranger") })
        {
            const auto to = dir.getChildFile (as + ".vst3"); check (from.isDirectory() ? from.copyDirectoryTo (to) : from.copyFileTo (to), "copy"); auto e = d[0]; e.fileOrIdentifier = to.getFullPathName(); HostedModule::Ptr h = new HostedModule(); const int before = host->opened; const auto why = h->load (e, 48000, true);
            if (as == name) check (h->inst != nullptr && File (h->desc.fileOrIdentifier) == from, "the installed " + name + " is loaded instead of the copy " + why); else check (h->inst == nullptr && host->opened == before && why == "Blocked untrusted plugin path", "a working plugin under a strange name is refused: " + why);
        }
        removeAll (dir); return;
    }
    check (false, name + " is not installed");
}

//============================================================================== the host's bypass
void hostBypass()
{
    allocs = 0; auto want = [] (RafProcessor& p) { p.setLatencySamples (p.rack.getLatency()); return p.getLatencySamples(); };
    struct Case { const char* name; int latency; std::function<void (Rack&)> build; }; auto one = [] (const char* type, std::initializer_list<std::pair<const char*, float>> set, int lane = 0) { return [=, set = std::vector<std::pair<const char*, float>> (set)] (Rack& r) { auto m = r.addInternal (lane, -1, type); for (auto& s : set) m->find (s.first)->setValue (s.second); }; };
    const auto pitch = one ("pitch", { { "semi", 5 } }), spect = one ("spect", {}), limit = one ("limit", {}), linear = one ("proeq", { { "phase", 2 } }); auto protect = [] (Rack& r) { r.master->params[2]->setValue ((float) OutputGuard::tpLimit); };
    const std::vector<Case> cases { { "empty rack", 0, [] (Rack&) {} }, { "Drive, Delay", -1, [&] (Rack& r) { one ("dist", {}) (r); one ("delay", {}) (r); } }, { "Poly Pitch", 7200, pitch }, { "Spectral FX", 2047, spect }, { "Limiter", 87, limit }, { "Pro EQ Linear Phase", -1, linear }, { "Poly Pitch + TP Limit", -1, [&] (Rack& r) { pitch (r); protect (r); } },
        { "Spectral FX, Poly Pitch, Limiter in three lanes", 7200 + 2047 + 87, [&] (Rack& r) { one ("spect", {}) (r); one ("pitch", { { "semi", 5 } }, 1) (r); one ("limit", {}, 2) (r); } }, { "three Poly Pitch", 3 * 7200, [&] (Rack& r) { for (int i = 0; i < 3; ++i) pitch (r); } }, { "Multiband, Lin Phase", -1, [] (Rack& r) { r.setBands (3); r.setLinearSplit (true); } } };
    for (auto& c : cases)
    {
        auto p = make(); c.build (p->rack); p->rack.changed(); const int lat = want (*p), n = 256 * ((lat + 9600) / 256 + 1); check (c.latency < 0 || lat == c.latency, String (c.name) + ": latency " + String (lat));
        for (int before : { 0, 40 })      // from the start, and out of running sound
        {
            for (int i = 0; i < before; ++i) { Sig s = testSignal (256); block (*p, s, 0, 256, false); } Sig quiet (n); play (*p, quiet, [] (int) { return true; }); const auto y = play (*p, impulse (n, 1000, 0.5f, -0.25f), [] (int) { return true; });
            int first = -1; float rest = 0; for (int i = 0; i < n; ++i) if (y.l[(size_t) i] != 0 || y.r[(size_t) i] != 0) { if (first < 0) first = i; else rest = jmax (rest, std::abs (y.l[(size_t) i]), std::abs (y.r[(size_t) i])); }
            check (first - 1000 == lat && y.l[(size_t) jmax (0, first)] == 0.5f && y.r[(size_t) jmax (0, first)] == -0.25f && rest == 0, String (c.name) + ": the impulse comes " + String (first - 1000) + " samples later, reported " + String (lat)); if (before == 0) say (String (c.name) + ": reported " + String (lat) + ", bypassed sound " + String (first - 1000) + " samples late");
        }

        // Off and on again while a sine plays: nothing sharper than the sine itself, and the effects come back
        auto q = make(); c.build (q->rack); q->rack.changed(); const int late = want (*q), half = 256 * ((late + 24000) / 256), len = 2 * half + 256 * ((2 * late + 144000) / 256); const auto in = sine (220, len, 0.25f); const auto z = play (*q, in, [&] (int i) { return i >= half && i < 2 * half; }); const float base = kink (in, 2, len), off = kink (z, half - 64, half + 2048), on = kink (z, 2 * half - 64, 2 * half + 2 * late + 9600), wet = kink (z, late + 9600, half - 64);
        float wrong = 0; for (int i = half + 4800; i < 2 * half; ++i) wrong = jmax (wrong, std::abs (z.l[(size_t) i] - in.l[(size_t) (i - late)])); check (wrong < 1.0e-5f, String (c.name) + ": the bypassed sound is the input " + String (wrong)); say ("    kink against the sine: off " + String (off / base, 1) + "x, on " + String (on / base, 1) + "x (the effect itself " + String (wet / base, 1) + "x)"); check (off < 3 * jmax (base, wet) && on < 4 * jmax (base, wet), String (c.name) + ": no click");
        auto x = make(); c.build (x->rack); x->rack.changed(); want (*x); const auto straight = play (*x, in, [] (int) { return false; }); check (std::abs (dB (rms (z, len - 4800, len) / rms (straight, len - 4800, len))) < 1.5f, String (c.name) + ": the effects are back");
    }
    {   // Mono, blocks larger than announced, NaN at the input
        auto p = std::make_unique<RafProcessor>(); AudioProcessor::BusesLayout l; l.inputBuses.add (AudioChannelSet::mono()); l.inputBuses.add (AudioChannelSet::disabled()); l.outputBuses.add (AudioChannelSet::mono()); check (p->setBusesLayout (l), "mono"); p->prepareToPlay (48000, 256); pitch (p->rack); p->rack.changed(); const int lat = want (*p); const auto y = play (*p, impulse (20480, 1000, 0.5f), [] (int) { return true; }, 2048);
        int first = 0; while (first < y.size() && y.l[(size_t) first] == 0) ++first; check (first == 1000 + lat && y.l[(size_t) jmin (first, y.size() - 1)] == 0.5f, "mono: " + String (first - 1000) + " of " + String (lat)); play (*p, impulse (20480, 5000, 0.5f), [] (int i) { return i / 2048 % 2 == 0; }, 2048);
        auto q = make(); Sig s (2048); s.l[100] = std::numeric_limits<float>::quiet_NaN(); check (finite (play (*q, s, [] (int) { return true; })), "a broken input is cleaned"); AudioBuffer<float> none (4, 0); MidiBuffer m; q->processBlockBypassed (none, m);
    }
    {   // The latency changes, the protection comes on and a patch loads while bypassed
        auto p = make(); Sig s = testSignal (9600); auto off = [] (int) { return true; }; play (*p, s, off); limit (p->rack); p->rack.changed(); pump (150); check (finite (play (*p, s, off)), "limiter added"); protect (p->rack); pump (300); const int lat = want (*p); const auto y = play (*p, impulse (9600, 4000, 0.5f, 0.5f), off); int first = 0; while (first < 9600 && std::abs (y.l[(size_t) first]) < 0.4f) ++first; check (first - 4000 == lat && lat > 87, "latency changed while bypassed: " + String (first - 4000) + " of " + String (lat)); }
    check (allocs == 0, "no allocation on the audio thread");
}

//============================================================================== a hosted plugin that is busy
void hostBusy()
{
    allocs = 0; auto p = make(); HostedModule::Ptr h = new HostedModule(); auto* fake = new Fake(); h->id = 500; h->name = "Fake"; h->inst.reset (fake); h->mixIndex = h->params.size(); h->params.add (new Param (P::pct ("raf_mix", "Mix", 1))); h->prepare (48000, kMaxBlock); p->rack.lane (0).modules.add (h.get()); p->rack.changed(); p->setLatencySamples (p->rack.getLatency()); check (p->getLatencySamples() == 500, "latency 500");
    const auto in = sine (220, 256 * 100, 0.1f); Sig y (in.size()); WaitableEvent held, go;
    for (int k = 0; k < 100; ++k)
    {
        Sig s (256); std::copy_n (in.l.data() + k * 256, 256, s.l.data()); std::copy_n (in.r.data() + k * 256, 256, s.r.data()); const bool lock = k == 50 || k == 51, rest = k == 70; std::thread t; if (lock) { t = std::thread ([&] { const ScopedLock sl (fake->getCallbackLock()); held.signal(); go.wait (5000); }); held.wait (5000); } if (rest) fake->suspendProcessing (true);
        const auto t0 = Time::getMillisecondCounterHiRes(); block (*p, s, 0, 256, false); const double ms = Time::getMillisecondCounterHiRes() - t0; if (lock) { go.signal(); t.join(); check (ms < 100, "the audio thread does not wait"); } if (rest) fake->suspendProcessing (false); std::copy_n (s.l.data(), 256, y.l.data() + k * 256); std::copy_n (s.r.data(), 256, y.r.data() + k * 256);
    }
    auto off = [&] (int from, int to, float gain) { float d = 0; for (int i = from; i < to; ++i) d = jmax (d, std::abs (y.l[(size_t) i] - gain * in.l[(size_t) (i - 500)])); return d; };
    const float normal = off (10 * 256, 50 * 256, 2), busy = off (51 * 256 + 128, 52 * 256, 1), base = kink (in, 2, in.size()); say ("busy hosted plugin: clean sound in place, off by " + String (busy, 5) + "; kink " + String (kink (y, 50 * 256 - 8, 52 * 256) / base, 1) + "x, one resting block " + String (kink (y, 70 * 256 - 8, 71 * 256) / base, 1) + "x of the sine"); check (normal < 0.012f, "the plugin plays " + String (normal)); check (busy < 0.02f, "the clean sound comes as late as the plugin " + String (busy)); check (kink (y, 50 * 256 - 8, 51 * 256 + 200) < 25 * base, "the step is smoothed"); check (allocs == 0, "no allocation on the audio thread"); h = nullptr;
}

//============================================================================== the + FX list: the lit row is the one under the mouse, also while the wheel turns
void listHover()
{
    EffectBrowser b ([] (auto&) {}, [] {}); RafLook look; b.setLookAndFeel (&look); b.setAlwaysOnTop (true); b.addToDesktop (0); b.setTopLeftPosition (200, 200); b.setVisible (true); ListBox* list = nullptr; for (auto* c : b.getChildren()) if (auto* x = dynamic_cast<ListBox*> (c)) list = x; auto* peer = b.getPeer(); check (list != nullptr && peer != nullptr, "list is open"); if (list == nullptr || peer == nullptr) return;
    const auto mouse = MouseInputSource::InputSourceType::mouse; int64 time = Time::currentTimeMillis(); auto spot = [&] (int x, int y) { return b.getLocalPoint (list, Point<int> (x, y)).toFloat(); }; auto move = [&] (int x, int y) { peer->handleMouseEvent (mouse, spot (x, y), ModifierKeys(), 0, 0, time += 20); };
    auto wheel = [&] (int x, int y, float d) { MouseWheelDetails w {}; w.deltaY = d; peer->handleMouseWheel (mouse, spot (x, y), time += 20, w); };
    auto lit = [&] { const auto im = b.createComponentSnapshot (b.getLocalBounds()); std::vector<int> r; const int first = list->getRowContainingPosition (20, 0); for (int row = first; row < first + 20; ++row) { const auto at = list->getRowPosition (row, true); const int y = at.getY() + 4; if (y < 0 || y >= list->getHeight()) continue; const auto p = b.getLocalPoint (list, Point<int> (12, y)); if (im.getPixelAt (p.x, p.y) == col::cardHi) r.push_back (row); } return r; };
    int seen = 0; auto right = [&] (int x, int y, const String& what) { const int row = list->getRowContainingPosition (x, y); const auto l = lit(); const bool ok = l.empty() || (l.size() == 1 && l[0] == row); check (ok, what + ": row " + String (row) + " under the mouse, lit " + (l.empty() ? String ("none") : String (l[0]))); if (! l.empty()) ++seen; };
    for (int y = 12; y < 300; y += 24) { move (80, y); right (80, y, "move"); } check (seen >= 8, "rows light up when the mouse moves: " + String (seen)); seen = 0; const int before = list->getRowContainingPosition (80, 150);
    for (int i = 0; i < 30; ++i) { wheel (80, 150, -0.15f); right (80, 150, "wheel down " + String (i)); } check (list->getRowContainingPosition (80, 150) > before + 10, "the wheel scrolls"); check (seen >= 20, "a row stays lit while scrolling: " + String (seen)); for (int i = 0; i < 8; ++i) { wheel (80, 150, 0.15f); right (80, 150, "wheel up " + String (i)); }
    peer->handleMouseEvent (mouse, { 100.0f, 8.0f }, ModifierKeys(), 0, 0, time += 20); check (lit().empty(), "nothing is lit once the mouse has left the list"); b.removeFromDesktop(); b.setLookAndFeel (nullptr);
}

//============================================================================== tail
void tailLength()
{
    auto p = make(); check (p->getTailLengthSeconds() == 0, "empty rack"); auto len = [] (std::initializer_list<const char*> types) { auto q = make(); int lane = 0; for (auto* t : types) check (q->rack.addInternal (lane++ % 4, -1, t) != nullptr, String (t) + " exists"); return q->getTailLengthSeconds(); };
    check (len ({ "proeq", "comp", "dist", "limit", "multi", "filter", "gain" }) == 0, "effects without a tail"); for (auto* t : { "reverb", "delay", "grain", "spect", "reson", "comb" }) check (len ({ "dist", t }) >= 32, String (t) + " rings on"); for (auto* t : { "revers", "stutter", "tape", "vari", "tshape", "chorus", "flanger", "phaser", "disp", "pitch" }) { const double s = len ({ t }); check (s > 0 && s < 32, String (t) + " " + String (s, 0) + " s"); }
    auto m = p->rack.addInternal (0, -1, "reverb"); check (p->getTailLengthSeconds() >= 32, "a Reverb was added"); p->rack.removeModule (m->id); check (p->getTailLengthSeconds() == 0, "and removed"); { auto q = make(); HostedModule::Ptr h = new HostedModule(); h->id = 500; q->rack.lane (0).modules.add (h.get()); q->rack.changed(); check (q->getTailLengthSeconds() >= 32, "a hosted plugin"); }
    // What the tail is for: a Reverb of 30 s still sounds long after the old limit of 10 s
    One r ("reverb"); r.set ("mix", 1); r.set ("decay", 30000); r.go (testSignal (48000)); float late = 0; for (int s = 0; s < 14; ++s) late = rms (r.go (Sig (48000)), 0, 48000); say ("Reverb, Decay 30 s: " + String (dB (late), 1) + " dB 14 s after the end of the input"); check (late > 1.0e-4f, "the tail is still there");
}
