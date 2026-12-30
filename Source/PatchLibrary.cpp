#include "Presets.h"
#include "Granulator.h"

using namespace juce;
static constexpr int kFactoryVersion = 4;       // when this goes up the files in the Factory folder are renewed

File PatchLibrary::root()       { return rootOverride != File() ? rootOverride : PluginHost::dataFolder().getChildFile ("Patches"); }
File PatchLibrary::userFolder() { return root().getChildFile ("User"); }
File PatchLibrary::samples()    { return root().getChildFile ("Samples"); }
File PatchLibrary::legacy()     { return rootOverride != File() ? rootOverride.getChildFile ("Legacy") : File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Raf").getChildFile ("Presets"); }

const StringArray& PatchLibrary::categories() { static const StringArray c { "808 & Bass", "Vocals", "Transitions", "Glitch & Granular", "Multiband", "Space & Texture" }; return c; }
const StringArray& PatchLibrary::filters() { static const StringArray c = [] { StringArray a { "All", "Favorites", "User" }; a.addArray (categories()); return a; }(); return c; }

String PatchLibrary::key (const PatchInfo& p) { return p.file.isAChildOf (root()) ? p.file.getRelativePathFrom (root()).replaceCharacter ('\\', '/') : p.file.getFullPathName(); }

// Only the head of the file is read, so patches with a large VST3 state do not slow the list down
bool PatchLibrary::header (const File& f, PatchInfo& out)
{
    FileInputStream in (f); if (! in.openedOk()) return false; MemoryBlock mb; in.readIntoMemoryBlock (mb, 8192); const auto s = String::createStringFromData (mb.getData(), (int) mb.getSize()); out.file = f; out.name = f.getFileNameWithoutExtension();
    const int a = s.indexOf ("<RAFPATCH"); if (a < 0) return s.contains ("<RAF ");
    const int e = s.indexOfChar (a, '>'); if (e < 0) return false;      // '>' inside an attribute is written as &gt; in XML
    auto x = parseXML (s.substring (a, e).trimCharactersAtEnd ("/") + "/>"); if (x == nullptr) return false;
    out.name = x->getStringAttribute ("name", out.name); out.category = x->getStringAttribute ("category"); out.description = x->getStringAttribute ("description"); return true;
}

ValueTree PatchLibrary::factoryTree (int i)
{
    auto& list = getFactoryPresets(); if (! isPositiveAndBelow (i, (int) list.size())) return {};
    Rack r; r.prepare (48000); list[(size_t) i].build (r); r.presetName = list[(size_t) i].name; r.shownLanes = jmax (3, r.usedLanes()); return r.toTree (false);
}
int PatchLibrary::factoryIndex (const String& n) { auto& l = getFactoryPresets(); for (int i = 0; i < (int) l.size(); ++i) if (l[(size_t) i].name == n) return i; return -1; }

static std::unique_ptr<XmlElement> wrap (const ValueTree& t, const String& name, const String& cat, const String& desc)
{
    auto x = std::make_unique<XmlElement> ("RAFPATCH"); x->setAttribute ("format", 1); x->setAttribute ("name", name); x->setAttribute ("category", cat); x->setAttribute ("description", desc);
    if (auto c = t.createXml()) x->addChildElement (c.release()); return x;
}

void PatchLibrary::writeFactory()
{
    const auto dir = root().getChildFile ("Factory"), stamp = dir.getChildFile ("version.txt"); if (stamp.loadFileAsString().getIntValue() == kFactoryVersion || ! dir.createDirectory()) return;
    auto& l = getFactoryPresets(); bool ok = true;
    for (int i = 1; i < (int) l.size(); ++i) { auto& p = l[(size_t) i]; const auto f = dir.getChildFile (p.category).getChildFile (File::createLegalFileName (p.name) + ".rafpatch"); ok = f.getParentDirectory().createDirectory().wasOk() && wrap (factoryTree (i), p.name, p.category, p.description)->writeTo (f) && ok; }
    if (ok) stamp.replaceWithText (String (kFactoryVersion));
}

void PatchLibrary::refresh()
{
    loaded = true; items.clear(); writeFactory(); const auto dir = root().getChildFile ("Factory"); auto& l = getFactoryPresets(); StringArray builtin;
    for (int i = 1; i < (int) l.size(); ++i)
    {
        auto& p = l[(size_t) i]; PatchInfo x; x.file = dir.getChildFile (p.category).getChildFile (File::createLegalFileName (p.name) + ".rafpatch");
        x.name = p.name; x.category = p.category; x.description = p.description; x.index = i; x.factory = true; builtin.add (x.file.getFullPathName()); items.push_back (x);
    }
    auto scan = [&] (const File& d, const String& pattern, bool factory)
    {
        if (! d.isDirectory()) return; auto fs = d.findChildFiles (File::findFiles, true, pattern); fs.sort();
        for (auto& f : fs) { if (builtin.contains (f.getFullPathName(), true)) continue; PatchInfo x; x.factory = factory; if (header (f, x)) items.push_back (x); }
    };
    scan (dir, "*.rafpatch", true); scan (userFolder(), "*.rafpatch", false); scan (legacy(), "*.raf", false);
    std::stable_sort (items.begin(), items.end(), [] (auto& a, auto& b) { auto rank = [] (auto& p) { const int i = categories().indexOf (p.category); return i < 0 ? 99 : i; }; const int x = rank (a), y = rank (b); return x != y ? x < y : a.name.compareNatural (b.name) < 0; });
    favorites = StringArray::fromLines (root().getChildFile ("favorites.txt").loadFileAsString()); favorites.removeEmptyStrings();
}

std::vector<PatchInfo> PatchLibrary::filtered (const String& filter, const String& search)
{
    const auto words = StringArray::fromTokens (search.toLowerCase(), " ", ""); std::vector<PatchInfo> out;
    for (auto& p : all())
    {
        if (filter == "Favorites" ? ! isFavorite (p) : filter == "User" ? p.factory : filter != "All" && p.category != filter) continue;
        const auto hay = (p.name + " " + p.category + " " + p.description).toLowerCase(); bool ok = true; for (auto& w : words) ok = ok && hay.contains (w); if (ok) out.push_back (p);
    }
    return out;
}

void PatchLibrary::setFavorite (const PatchInfo& p, bool on) { all(); if (on) favorites.addIfNotAlreadyThere (key (p)); else favorites.removeString (key (p)); saveFavorites(); }
void PatchLibrary::saveFavorites() { root().createDirectory(); root().getChildFile ("favorites.txt").replaceWithText (favorites.joinIntoString ("\n")); }

ValueTree PatchLibrary::tree (const PatchInfo& p, String& error)
{
    if (p.index >= 0) return factoryTree (p.index);
    auto x = parseXML (p.file); if (x == nullptr) { error = p.file.existsAsFile() ? "The patch file is damaged" : "The patch file was not found"; return {}; }
    auto t = ValueTree::fromXml (*x); if (t.hasType ("RAFPATCH")) t = t.getChildWithName ("RAF").createCopy(); if (! t.hasType ("RAF")) { error = "This is not a Raf patch"; return {}; } t.setProperty ("name", p.name, nullptr);
    // If a sample file was moved: first Raf's Samples folder, then next to the patch
    for (auto lane : t) if (lane.hasType ("LANE")) for (auto m : lane) if (m.hasProperty ("sample"))
    {
        const auto path = m["sample"].toString(); if (File::isAbsolutePath (path) && File (path).existsAsFile()) continue;
        const auto n = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false); if (n.isEmpty()) continue;
        for (auto& c : { samples().getChildFile (n), p.file.getSiblingFile (n) }) if (c.existsAsFile()) { m.setProperty ("sample", c.getFullPathName(), nullptr); break; }
    }
    return t;
}
bool PatchLibrary::load (Rack& r, const PatchInfo& p, String& error, std::function<void()> done) { auto t = tree (p, error); if (! t.isValid()) return false; r.loadSmooth (t, std::move (done)); return true; }
void PatchLibrary::init (Rack& r, std::function<void()> done) { ValueTree t ("RAF"); t.setProperty ("version", kStateVersion, nullptr); t.setProperty ("name", "Init", nullptr); r.loadSmooth (t, std::move (done)); }

static String legal (const String& n) { return File::createLegalFileName (n.trim()).trimCharactersAtEnd (". "); }
File PatchLibrary::fileFor (const String& name, const String& cat) { const auto n = legal (name); return n.isEmpty() ? File() : (categories().contains (cat) ? userFolder().getChildFile (cat) : userFolder()).getChildFile (n + ".rafpatch"); }

bool PatchLibrary::save (Rack& r, const String& name, const String& cat, const String& desc, bool copySamples, String& error, PatchInfo* out)
{
    const auto f = fileFor (name, cat); if (f == File()) { error = "Please enter a name"; return false; } r.flushSwitch(); auto t = r.toTree (false); t.setProperty ("name", name.trim(), nullptr);
    if (copySamples) for (auto lane : t) if (lane.hasType ("LANE")) for (auto m : lane) if (m.hasProperty ("sample"))
    {
        const File src (m["sample"].toString()); if (! src.existsAsFile() || src.isAChildOf (samples())) continue; if (! samples().createDirectory()) { error = "Could not create " + samples().getFullPathName(); return false; }
        auto dst = samples().getChildFile (src.getFileName()); if (dst.existsAsFile() && ! dst.hasIdenticalContentTo (src)) dst = dst.getNonexistentSibling();
        if (! dst.existsAsFile() && ! src.copyFileTo (dst)) { error = "Could not copy the sample"; return false; } m.setProperty ("sample", dst.getFullPathName(), nullptr);
    }
    if (! f.getParentDirectory().createDirectory() || ! wrap (t, name.trim(), cat, desc.trim())->writeTo (f)) { error = "Could not write " + f.getFullPathName(); return false; }
    r.presetName = name.trim(); refresh(); for (auto& p : items) if (p.file == f && out != nullptr) *out = p; r.sendChangeMessage(); return true;
}

bool PatchLibrary::rename (const PatchInfo& p, const String& newName, String& error, PatchInfo* out)
{
    const auto n = legal (newName); if (p.factory || n.isEmpty()) { error = "Please enter a name"; return false; }
    const auto dst = p.file.getSiblingFile (n + p.file.getFileExtension()); const bool same = dst.getFullPathName().equalsIgnoreCase (p.file.getFullPathName()); if (! same && dst.existsAsFile()) { error = "A patch with this name already exists"; return false; }
    auto x = parseXML (p.file); if (x == nullptr) { error = "The patch file is damaged"; return false; } const bool wrapped = x->hasTagName ("RAFPATCH"); if (wrapped) x->setAttribute ("name", newName.trim());
    if (! x->writeTo (dst)) { error = "Could not write the file"; return false; } if (! same) p.file.deleteFile();       // after the new file is written
    PatchInfo q = p; q.file = dst; q.name = wrapped ? newName.trim() : n; if (const int i = favorites.indexOf (key (p)); i >= 0) { favorites.set (i, key (q)); saveFavorites(); } refresh(); if (out != nullptr) *out = q; return true;
}

bool PatchLibrary::remove (const PatchInfo& p) { if (p.factory || ! (rootOverride != File() ? p.file.deleteFile() : p.file.moveToTrash())) return false;      /* the tests must not fill the recycle bin */ favorites.removeString (key (p)); saveFavorites(); refresh(); return true; }

StringArray PatchLibrary::missing (const Rack& r)
{
    StringArray s; for (int i = 0; i < kNumLanes; ++i) for (auto* m : r.lane (i).modules)
    {
        if (auto* g = dynamic_cast<Granulator*> (m)) { if (g->wantedFile() != File() && g->getSample() == nullptr) s.add ("Sample not found: " + g->wantedFile().getFileName()); }
        else if (auto* h = dynamic_cast<HostedModule*> (m)) if (h->inst == nullptr) s.add ("Plugin not available: " + h->name);
    }
    return s;
}
bool PatchLibrary::usesSamples (const Rack& r) { for (int i = 0; i < kNumLanes; ++i) for (auto* m : r.lane (i).modules) if (auto* g = dynamic_cast<Granulator*> (m)) if (g->getSample() != nullptr) return true; return false; }
bool PatchLibrary::locate (Rack& r, const File& f)
{
    for (int i = 0; i < kNumLanes; ++i) for (auto* m : r.lane (i).modules) if (auto* g = dynamic_cast<Granulator*> (m)) if (g->wantedFile() != File() && g->getSample() == nullptr) { const bool ok = g->loadFile (f).isEmpty(); if (ok) r.commit(); return ok; }
    return false;
}

void Presets::loadFactory (Rack& r, int i) { r.fromTree (PatchLibrary::factoryTree (i)); r.commit(); }
