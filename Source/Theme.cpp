#include "Theme.h"
#include <map>

using namespace juce;

ThemePalette ThemePalette::rafDark()
{
    ThemePalette t; auto c = [] (uint32 rgb) { return Colour (0xff000000u | rgb); };
    t.bg = c (0x15171a); t.panel = c (0x1d2024); t.card = c (0x282c32); t.cardHi = c (0x353b44); t.line = c (0x0d0e10); t.track = c (0x3d434d);
    t.text = c (0xe6e8ec); t.dim = c (0x9097a3); t.accent = c (0xffb454); t.warn = c (0xff6b5e); t.led = c (0x7ee08a); t.muteOn = c (0xff8a5c); t.solo = c (0xf0e06a); t.link = c (0x6db3ff);
    const uint32 m[] { 0x7ee08a, 0x7ee08a, 0x7ee08a, 0x7ee08a, 0xc6e05a, 0xff6b5e }, s[] { 0x5fd4c4, 0xb98cff, 0x6db3ff, 0xff7eb0, 0xc6e05a, 0xff8a5c, 0x7ee08a, 0xe07af0, 0x8f9dff, 0xf0e06a }, k[] { 0x5fb0e8, 0xef6f5e, 0xe6b84c, 0xa98bf0, 0xee7fb8, 0x58c79a, 0x9aa3b0, 0xd7dbe2 };
    for (int i = 0; i < 6; ++i) t.meters[i] = c (m[i]); for (int i = 0; i < 10; ++i) t.sources[i] = c (s[i]); for (int i = 0; i < 8; ++i) t.categories[i] = c (k[i]);
    return t;
}

float ThemePalette::contrast (Colour a, Colour b)
{
    auto lum = [] (Colour c) { auto f = [] (float x) { return x <= 0.03928f ? x / 12.92f : std::pow ((x + 0.055f) / 1.055f, 2.4f); }; return 0.2126f * f (c.getFloatRed()) + 0.7152f * f (c.getFloatGreen()) + 0.0722f * f (c.getFloatBlue()); };
    const float x = lum (a), y = lum (b); return (jmax (x, y) + 0.05f) / (jmin (x, y) + 0.05f);
}

// Moves a colour towards white or black until it is readable on all the given backgrounds
static Colour readable (Colour c, std::initializer_list<Colour> backs, float target)
{
    auto worst = [&] (Colour x) { float w = 21; for (auto b : backs) w = jmin (w, ThemePalette::contrast (x, b)); return w; };
    const Colour to = worst (Colour (0xffffffffu)) >= worst (Colour (0xff000000u)) ? Colour (0xffffffffu) : Colour (0xff000000u);
    for (int i = 0; i < 20; ++i) { const auto x = c.interpolatedWith (to, (float) i / 20.0f); if (worst (x) >= target) return x; } return to;
}

ThemePalette ThemePalette::fromFl (const String& themeText)
{
    std::map<String, String> kv; for (auto& l : StringArray::fromLines (themeText)) if (l.containsChar ('=')) kv[l.upToFirstOccurrenceOf ("=", false, false).trim().trimCharactersAtStart (String::charToString (0xfeff))] = l.fromFirstOccurrenceOf ("=", false, false).trim();
    auto num = [&] (const char* k, int def) { auto it = kv.find (k); return it != kv.end() ? it->second.getIntValue() : def; };
    // Colours are signed 32-bit decimal numbers. Selected and TextColor are in RGB order, Highlight/Mute/Meter* in BGR order.
    // (Sytrus theme: Selected = FDA73F, Highlight = 3FA7FD, i.e. the same orange.) Alpha is 0 in some themes and is not used.
    auto rgb = [&] (const char* k, uint32 def) { auto it = kv.find (k); return Colour (0xff000000u | (it != kv.end() ? (uint32) it->second.getLargeIntValue() : def)); };
    auto bgr = [&] (const char* k, uint32 def) { const auto c = rgb (k, def); return Colour (c.getBlue(), c.getGreen(), c.getRed()); };

    // Surfaces: FL's slate base (hue 203, saturation 0.2) shifted by the theme's Hue/Saturation/Lightness/Contrast values
    const float f = jlimit (-1.0f, 1.0f, (float) num ("Lightness", 0) / 256.0f), sat = jlimit (0.0f, 0.6f, 0.2f * (1.0f + (float) num ("Saturation", 0) / 256.0f)); float hue = (203.0f - (float) num ("Hue", 0)) / 360.0f; hue -= std::floor (hue);
    const float mid = f < 0 ? 0.215f * (1.0f + 0.92f * f) : 0.215f + (0.96f - 0.215f) * f, k = jlimit (0.6f, 1.8f, (1.0f + (float) num ("Contrast", 0) / 128.0f) * (f < 0 ? 1.0f + 0.6f * f : 1.0f - 0.3f * f)); const bool light = mid > 0.5f;
    auto surface = [&] (float offset) { return Colour::fromHSL (hue, sat, jlimit (0.012f, 0.97f, mid + offset * k), 1.0f); };

    ThemePalette t; t.panel = surface (0); t.bg = surface (-0.05f); t.card = surface (0.05f); t.cardHi = surface (0.115f); t.line = surface (-0.115f); t.track = surface (light ? -0.16f : 0.195f); t.ledForModules = true;
    t.text = readable (rgb ("TextColor", 0xc9cfd3), { t.panel, t.card, t.line, t.bg }, 4.5f); t.dim = readable (t.text.interpolatedWith (t.card, 0.38f), { t.panel, t.card }, 3.0f);
    auto vivid = [&] (Colour c, float target = 2.5f) { return readable (c, { t.card, t.panel, t.line }, target); };
    t.accent = vivid (bgr ("Highlight", 0x4492fb)); const auto selected = vivid (rgb ("Selected", 0xa8e44a)); t.led = t.muteOn = vivid (bgr ("Mute", 0x08d078)); t.solo = t.link = selected; t.warn = vivid (Colour (0xffff6b5e), 3.0f);
    static const uint32 dm[] { 0x4edcb8, 0x4edcb8, 0x4ed0d8, 0x4ec5ee, 0x4492fb, 0x3078fd }; for (int i = 0; i < 6; ++i) t.meters[i] = readable (bgr (("Meter" + String (i)).toRawUTF8(), dm[i]), { t.line }, 1.8f);

    // Modulator and category colours are derived from the accent colour: distinct from each other but in keeping with the theme
    const float h0 = t.accent.getHue(), s0 = jlimit (0.42f, 0.72f, t.accent.getSaturation()), v0 = light ? 0.62f : 0.94f; auto spin = [&] (float turn, float s) { return vivid (Colour::fromHSV (h0 + turn - std::floor (h0 + turn), s, v0, 1.0f)); };
    t.sources[0] = selected; for (int i = 1; i < 10; ++i) t.sources[i] = spin (0.381966f * (float) i, s0); for (int i = 0; i < 6; ++i) t.categories[i] = spin ((float) i / 6.0f, s0 * 0.85f); t.categories[6] = t.dim; t.categories[7] = t.text;
    return t;
}

//==============================================================================
File ThemeManager::settingsFile() { return settingsOverride != File() ? settingsOverride : File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Raf").getChildFile ("settings.json"); }

File ThemeManager::currentFlTheme()
{
    if (flOverride != File()) return flOverride;
    auto root = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Image-Line");
   #if JUCE_WINDOWS
    // FL keeps the location here if the user moved the data folder
    const auto moved = WindowsRegistry::getValue ("HKEY_CURRENT_USER\\Software\\Image-Line\\Shared\\Paths\\Shared data"); if (moved.isNotEmpty() && File::isAbsolutePath (moved)) root = File (moved);
   #endif
    return root.getChildFile ("FL Studio/Settings/Themes/__current.flstheme");
}

File ThemeManager::flThemeFolder (File programs)
{
    if (const auto here = currentFlTheme().getParentDirectory(); here.isDirectory()) return here;
    if (programs == File()) programs = File::getSpecialLocation (File::globalApplicationsDirectory);
    File newest; for (auto& f : programs.getChildFile ("Image-Line").findChildFiles (File::findDirectories, false, "FL Studio*"))
        if (f.getChildFile ("Artwork/Themes").isDirectory() && (newest == File() || f.getFileName().compareNatural (newest.getFileName()) > 0)) newest = f;
    return newest == File() ? File::getSpecialLocation (File::userDocumentsDirectory) : newest.getChildFile ("Artwork/Themes");
}

ThemeManager::ThemeManager()
{
    const auto v = JSON::parse (settingsFile().loadFileAsString()); const auto m = v["theme"].toString(); mode = m == "fl" ? syncFl : m == "file" ? fromFile : rafDark; const auto p = v["themeFile"].toString(); if (File::isAbsolutePath (p)) file = File (p);
    apply (true);
}

String ThemeManager::label() const { return mode == rafDark ? "Raf Dark" : mode == syncFl ? "FL Theme" : file.getFileNameWithoutExtension(); }

bool ThemeManager::apply (bool force)
{
    if (mode == rafDark) { activeTheme = ThemePalette::rafDark(); return true; }
    const auto f = mode == syncFl ? currentFlTheme() : file; const bool exists = f.existsAsFile(); const auto time = f.getLastModificationTime();
    if (! force && exists == existed && time == stamp) return false;
    const auto text = exists ? f.loadFileAsString() : String(); if (exists && ! force && ! text.contains ("Highlight=")) return false;      // FL may be writing the file: look again next time
    existed = exists; stamp = time; activeTheme = ThemePalette::fromFl (text); return true;
}

void ThemeManager::set (Mode m, const File& f)
{
    mode = m; if (m == fromFile) file = f; apply (true);
    auto* o = new DynamicObject(); o->setProperty ("theme", mode == syncFl ? "fl" : mode == fromFile ? "file" : "raf"); o->setProperty ("themeFile", file.getFullPathName()); settingsFile().getParentDirectory().createDirectory(); settingsFile().replaceWithText (JSON::toString (var (o)));
    sendChangeMessage();
}

void ThemeManager::poll()
{
    if (mode != syncFl) return; const auto now = Time::getMillisecondCounter(); if (now - lastPoll < 2000) return; lastPoll = now; if (apply (false)) sendChangeMessage();
}
