#include "HostedModule.h"

#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <winioctl.h>
#endif

// Which VST3 files may be loaded. A patch or a project names its plugins by path, and a patch can come from anyone: loading a VST3 means running its code.
// So a path counts only if it leads to a file inside the standard VST3 folders of this computer.
// Everything here works on the text first. The disk is read only below a standard folder, and links are read, not followed: a path or a link
// to another computer is refused before Windows opens a connection (which would already hand over the user's login name and hash).
namespace
{
using juce::String;

// "C:\Folder\File" in its simplest form: no network path, no "..", no other stream of a file, nothing that Windows would rewrite
bool isPlain (const String& p)
{
    if (p.length() < 4 || ! juce::CharacterFunctions::isLetter (p[0]) || p[0] > 127 || p[1] != ':' || p[2] != '\\') return false;
    if (p.substring (2).containsAnyOf (":<>\"|?*")) return false; for (auto c : p) if (c < 32) return false;
    for (auto& part : juce::StringArray::fromTokens (p.substring (3), "\\", "")) if (part.isEmpty() || part.endsWithChar ('.') || part.endsWithChar (' ')) return false;
    return true;
}
bool isInside (const String& p, const String& folder) { return p.length() > folder.length() + 1 && p.startsWithIgnoreCase (folder) && p[folder.length()] == '\\'; }

#if JUCE_WINDOWS
bool onThisComputer (const String& p) { const auto type = GetDriveTypeW (p.substring (0, 3).toWideCharPointer()); return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK; }

// The place a symbolic link or a junction points to, read from the link itself. Empty: not a link of these two kinds
String readLink (const String& link, const String& parent)
{
    const HANDLE h = CreateFileW (link.toWideCharPointer(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr); if (h == INVALID_HANDLE_VALUE) return {};
    alignas (8) char data[16384] {}; DWORD size = 0; const bool ok = DeviceIoControl (h, FSCTL_GET_REPARSE_POINT, nullptr, 0, data, sizeof (data), &size, nullptr) != 0; CloseHandle (h); if (! ok || size < 20) return {};

    // REPARSE_DATA_BUFFER: tag (4), length (2), reserved (2), offset and length of the target (2 + 2) and of its display name (2 + 2), for symbolic links flags (4), then the text
    auto word = [&] (int at) { juce::uint16 v; std::memcpy (&v, data + at, 2); return (int) v; }; DWORD tag; std::memcpy (&tag, data, 4);
    const bool symlink = tag == IO_REPARSE_TAG_SYMLINK; if (! symlink && tag != IO_REPARSE_TAG_MOUNT_POINT) return {};
    const int text = (symlink ? 20 : 16) + word (8), length = word (10); if (length <= 0 || text + length > (int) size) return {}; std::vector<wchar_t> w ((size_t) length / 2 + 1, 0); std::memcpy (w.data(), data + text, (size_t) length);
    String to (w.data()); if (symlink && (word (16) & 1) != 0) { auto parts = juce::StringArray::fromTokens (parent + "\\" + to.replaceCharacter ('/', '\\'), "\\", ""); for (int i = 1; i < parts.size();) if (parts[i] == ".." && i > 1) { parts.removeRange (i - 1, 2); --i; } else if (parts[i] == "." || parts[i].isEmpty()) parts.remove (i); else ++i; to = parts.joinIntoString ("\\"); }
    if (to.startsWith ("\\??\\") || to.startsWith ("\\\\?\\")) to = to.substring (4); while (to.length() > 3 && to.endsWithChar ('\\')) to = to.dropLastCharacters (1); return to;
}

// Walks from the drive down and replaces every link by its target. False: a part is missing, or a link leads off this computer.
// outside is set if a link was met that anybody could have made, i.e. one that does not stand in the folder "keeper"
bool findReal (String path, String& real, const String& keeper, bool& outside)
{
    for (int hops = 0; hops < 16; ++hops)
    {
        if (! isPlain (path) || ! onThisComputer (path)) return false;
        const auto parts = juce::StringArray::fromTokens (path.substring (3), "\\", ""); String at = path.substring (0, 2); bool again = false;
        for (int i = 0; i < parts.size() && ! again; ++i)
        {
            const auto next = at + "\\" + parts[i]; WIN32_FIND_DATAW f; const HANDLE h = FindFirstFileW (next.toWideCharPointer(), &f); if (h == INVALID_HANDLE_VALUE) return false; FindClose (h);
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 || ! IsReparseTagNameSurrogate (f.dwReserved0)) { at = next; continue; }
            const auto to = readLink (next, at); if (to.isEmpty()) return false; if (! at.equalsIgnoreCase (keeper) && ! isInside (at, keeper)) outside = true;
            path = to; for (int k = i + 1; k < parts.size(); ++k) path << "\\" << parts[k]; again = true;
        }
        if (! again) { real = at; return true; }
    }
    return false;
}
#endif
}

// The standard folders as Windows and the VST3 rules define them. Common Files belongs to the administrator; the second one lies in the user's own folder
juce::StringArray PluginHost::vst3Folders() const
{
    juce::StringArray r; if (! testFolders.isEmpty()) return testFolders; const auto all = juce::VST3PluginFormat().getDefaultLocationsToSearch();
    for (int i = 0; i < all.getNumPaths(); ++i) { auto p = all.getRawString (i).unquoted().replaceCharacter ('/', '\\'); while (p.endsWithChar ('\\')) p = p.dropLastCharacters (1); if (isPlain (p)) r.addIfNotAlreadyThere (p, true); } return r;
}

bool PluginHost::isTrustedVst3Path (const juce::String& given) const
{
   #if JUCE_WINDOWS
    const auto path = given.replaceCharacter ('/', '\\'); if (! isPlain (path) || ! path.endsWithIgnoreCase (".vst3")) return false;
    const auto folders = vst3Folders(); int home = -1; for (int i = 0; i < folders.size() && home < 0; ++i) if (isInside (path, folders[i])) home = i; if (home < 0) return false;

    // Where the standard folders really are: somebody may have moved a whole folder to another drive
    const auto common = testFolders.isEmpty() ? juce::File::getSpecialLocation (juce::File::windowsProgramFilesCommon).getFullPathName() + "\\VST3" : testKeeper; juce::StringArray real; String keeper, base; bool any = false;
    for (int i = 0; i < folders.size(); ++i) if (String r; findReal (folders[i], r, {}, any)) { real.add (r); if (i == home) base = r; if (folders[i].equalsIgnoreCase (common)) keeper = r; }
    if (base.isEmpty()) return false;

    // Links in the administrator's folder may lead to another drive of this computer: a patch cannot make them. Any other link has to end in a standard folder again
    auto good = [&] (const String& p) { bool outside = false; String r; if (! findReal (p, r, keeper, outside)) return false; if (! outside) return true; for (auto& f : real) if (isInside (r, f)) return true; return false; };
    const auto whole = base + path.substring (folders[home].length()); if (! good (whole)) return false;

    // A bundle is a folder: what the loader opens inside it must not be a link to somewhere else either
    const DWORD a = GetFileAttributesW (whole.toWideCharPointer()); if (a == INVALID_FILE_ATTRIBUTES) return false; if ((a & FILE_ATTRIBUTE_DIRECTORY) == 0) return true;
    const auto file = path.fromLastOccurrenceOf ("\\", false, false);
    for (auto* inside : { "\\Contents", "\\Contents\\x86_64-win", "\\Contents\\x86_64-win\\*", "\\Contents\\Resources", "\\Contents\\Resources\\moduleinfo.json", "\\Contents\\moduleinfo.json" })
    {
        const auto p = whole + String (inside).replace ("*", file); WIN32_FIND_DATAW f; const HANDLE h = FindFirstFileW (p.toWideCharPointer(), &f); if (h == INVALID_HANDLE_VALUE) continue; FindClose (h); if (! good (p)) return false;
    }
    return true;
   #else
    juce::ignoreUnused (given); return false;
   #endif
}

// The file to load for a path out of a patch, a project or a file dialog: the path itself, or the installed plugin of the same name. Empty: neither
juce::String PluginHost::locate (const juce::String& path, juce::String& error)
{
    if (isTrustedVst3Path (path)) return path;
    const auto name = path.replaceCharacter ('/', '\\').fromLastOccurrenceOf ("\\", false, false).upToLastOccurrenceOf (".", false, false);
    if (name.isNotEmpty()) for (auto& e : entries()) if (e.name.equalsIgnoreCase (name) && isTrustedVst3Path (e.path)) return e.path;
    bool standard = false; for (auto& f : vst3Folders()) standard = standard || (isPlain (path) && isInside (path, f)); error = standard ? "Plugin not found in standard VST3 folders" : "Blocked untrusted plugin path"; return {};
}
