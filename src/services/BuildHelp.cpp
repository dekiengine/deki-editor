#include "BuildHelp.h"

#include <deki-editor/Localization.h>

#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace DekiEditor
{

namespace
{

namespace fs = std::filesystem;

// A build's own files sit this deep under the project's folder
// (generated/build/packages/<name>/CMakeFiles/<target>.dir/editor/<File>.cpp.obj),
// and the compiler stops at 260 characters whatever Windows allows.
constexpr size_t kBuildTreeDepth = 140;
constexpr size_t kWindowsPathLimit = 260;
constexpr uintmax_t kBuildDiskSpace = 2ull * 1024 * 1024 * 1024;

bool Has(const std::string& text, const char* needle)
{
    return text.find(needle) != std::string::npos;
}

bool HasAny(const std::string& text, std::initializer_list<const char*> needles)
{
    for (const char* needle : needles)
    {
        if (Has(text, needle))
        {
            return true;
        }
    }
    return false;
}

std::string Lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::string Slashed(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

fs::path PathOf(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string LastFolder(const std::string& path)
{
    std::string trimmed = Slashed(path);
    while (!trimmed.empty() && trimmed.back() == '/')
    {
        trimmed.pop_back();
    }
    const size_t slash = trimmed.find_last_of('/');
    return slash == std::string::npos ? trimmed : trimmed.substr(slash + 1);
}

// A folder to suggest: short, at a drive's root, English letters only.
std::string SuggestedFolder(const std::string& name)
{
    std::string plain;
    for (const char c : name)
    {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x80 && (std::isalnum(u) || c == '-' || c == '_'))
        {
            plain += c;
        }
    }
    if (plain.empty())
    {
        plain = "my-project";
    }
#ifdef _WIN32
    return "C:\\deki\\" + plain;
#else
    return "~/deki/" + plain;
#endif
}

#ifdef _WIN32
// The code page programs without a manifest get, which is what the compiler
// and the linker are. The editor's own (GetACP) is UTF-8 by its manifest.
unsigned int SystemCodePage()
{
    wchar_t value[16] = {};
    DWORD size = sizeof(value) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", L"ACP", RRF_RT_REG_SZ,
                     nullptr, value, &size) == ERROR_SUCCESS)
    {
        const unsigned int page = static_cast<unsigned int>(wcstoul(value, nullptr, 10));
        if (page != 0)
        {
            return page;
        }
    }
    return GetACP();
}
#endif

// The first compiler error of `output` and the file it is in, with forward
// slashes. Both empty when there is none.
struct FirstError
{
    std::string file;
    std::string line;
    // The line of `file` the error is on, or 0.
    int lineNumber = 0;
    // The compiler's message, without the file and the "error:" before it.
    std::string message;
};

FirstError FindFirstError(const std::string& output)
{
    std::istringstream stream(output);
    std::string line;
    while (std::getline(stream, line))
    {
        size_t at = line.find(": fatal error:");
        if (at == std::string::npos)
        {
            at = line.find(": error:");
        }
        if (at == std::string::npos)
        {
            continue;
        }
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        const size_t messageAt = line.find("error:", at) + 6;
        const size_t messageStart = line.find_first_not_of(" \t", messageAt);
        const std::string message = messageStart == std::string::npos ? std::string() : line.substr(messageStart);
        int lineNumber = 0;
        std::string where = Slashed(line.substr(0, at));
        // "D:/p/src/Hero.cpp:12:5" loses its line and column; the drive's
        // colon stays.
        for (int i = 0; i < 2; ++i)
        {
            const size_t colon = where.find_last_of(':');
            if (colon == std::string::npos || colon < 2)
            {
                break;
            }
            const std::string tail = where.substr(colon + 1);
            if (tail.empty() || !std::all_of(tail.begin(), tail.end(), [](unsigned char c) { return std::isdigit(c); }))
            {
                break;
            }
            // The column is cut first, so the last number cut is the line.
            lineNumber = std::atoi(tail.c_str());
            where = where.substr(0, colon);
        }
        const size_t first = where.find_first_not_of(" \t");
        return { first == std::string::npos ? std::string() : where.substr(first), line, lineNumber, message };
    }
    return {};
}

// The package a file belongs to ("deki-audio" for .../packages/deki-audio/...),
// or empty.
std::string PackageOf(const std::string& file)
{
    static const std::string marker = "/packages/";
    const size_t at = file.rfind(marker);
    if (at == std::string::npos)
    {
        return {};
    }
    const size_t start = at + marker.size();
    const size_t end = file.find('/', start);
    return end == std::string::npos ? std::string() : file.substr(start, end - start);
}

// The file a "No such file or directory" error could not find, or empty.
std::string MissingInclude(const std::string& line)
{
    static const std::string before = "fatal error: ";
    static const std::string after = ": No such file or directory";
    const size_t start = line.find(before);
    const size_t end = line.find(after);
    if (start == std::string::npos || end == std::string::npos || end <= start + before.size())
    {
        return {};
    }
    return line.substr(start + before.size(), end - start - before.size());
}

// One sentence twice: in English, and in the editor's language.
struct Said
{
    std::string english;
    std::string shown;
};

// `format` with each "%s" replaced by the next of `args`, in order.
std::string Filled(const char* format, const std::vector<std::string>& args)
{
    std::string out;
    size_t next = 0;
    for (const char* c = format; *c; ++c)
    {
        if (c[0] == '%' && c[1] == 's' && next < args.size())
        {
            out += args[next++];
            ++c;
        }
        else
        {
            out += *c;
        }
    }
    return out;
}

// A sentence from an English format (wrapped in TrMark at the call, so the
// translation files list it) and what goes in its "%s" places.
Said Say(const char* format, const std::vector<std::string>& args = {})
{
    return { Filled(format, args), Filled(Tr(format), args) };
}

Said operator+(const Said& a, const Said& b)
{
    return { a.english + " " + b.english, a.shown + " " + b.shown };
}

BuildHelp Help(const Said& what, const Said& todo, bool ownCode = false)
{
    BuildHelp help;
    help.what = what.english;
    help.todo = todo.english;
    help.whatShown = what.shown;
    help.todoShown = todo.shown;
    help.ownCode = ownCode;
    return help;
}

Said SendReport()
{
    return Say(TrMark("If it stays, send a problem report: Help > Save a Problem Report."));
}

// The way to start a build over, which differs by what is being built.
Said StartOver(BuildKind kind)
{
    return kind == BuildKind::Code ? Say(TrMark("Use Edit > Maintenance > Full Clean, then build again."))
                                   : Say(TrMark("Use the Clean button in the Build panel, then build again."));
}

// The name a linker error could not find ("Hero::Jump()" for "undefined
// reference to `Hero::Jump()'"), or empty when `output` has no such error.
std::string MissingSymbol(const std::string& output)
{
    static const std::string marker = "undefined reference to ";
    const size_t at = output.find(marker);
    if (at == std::string::npos)
    {
        return {};
    }
    const size_t start = at + marker.size();
    size_t end = output.find_first_of("\r\n", start);
    if (end == std::string::npos)
    {
        end = output.size();
    }
    std::string name = output.substr(start, end - start);
    while (!name.empty() && (name.front() == '`' || name.front() == '\''))
    {
        name.erase(name.begin());
    }
    while (!name.empty() && (name.back() == '`' || name.back() == '\''))
    {
        name.pop_back();
    }
    return name;
}

// Whether `file` is one of the linker's own programs, whose "error:" line
// only says that linking failed.
bool IsLinkerProgram(const std::string& file)
{
    const std::string name = Lower(LastFolder(file));
    return HasAny(name, { "collect2", "ld.exe", "ld:", "clang++", "g++" }) || name == "ld";
}

// "Hero.cpp, line 12" for a file and its line. The same in every language:
// it is what the compiler's own line and a code editor say.
std::string FileAndLine(const std::string& file, int lineNumber)
{
    std::string text = LastFolder(file);
    if (lineNumber > 0)
    {
        text += ", line " + std::to_string(lineNumber);
    }
    return text;
}

// Whether `file` is inside the project's folder, outside its packages. A
// path that is not absolute is the build's own, so the project's.
bool IsProjectFile(const std::string& file, const std::string& projectPath)
{
    const std::string lowered = Lower(Slashed(file));
    if (lowered.size() < 2 || (lowered[0] != '/' && lowered[1] != ':'))
    {
        return true;
    }
    std::string project = Lower(Slashed(projectPath));
    while (!project.empty() && project.back() == '/')
    {
        project.pop_back();
    }
    return !project.empty() && lowered.rfind(project + "/", 0) == 0;
}

}  // namespace

bool FitsCodePage(const std::string& utf8Path, unsigned int codePage)
{
#ifdef _WIN32
    if (codePage == CP_UTF8 || utf8Path.empty())
    {
        return true;
    }
    const int size = static_cast<int>(utf8Path.size());
    const int wideLength = MultiByteToWideChar(CP_UTF8, 0, utf8Path.data(), size, nullptr, 0);
    if (wideLength <= 0)
    {
        return true;
    }
    std::wstring wide(static_cast<size_t>(wideLength), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8Path.data(), size, wide.data(), wideLength);
    BOOL replaced = FALSE;
    const int length =
        WideCharToMultiByte(codePage, WC_NO_BEST_FIT_CHARS, wide.data(), wideLength, nullptr, 0, nullptr, &replaced);
    if (length <= 0 || replaced)
    {
        return false;
    }
    // In the two-byte code pages of Japanese (932), Chinese (936, 950) and
    // Korean (949) Windows, some letters' second byte is 0x5C, the byte of
    // '\\' (in Japanese, 表, ソ and 能 among them). A program that reads its
    // paths a byte at a time takes it for a folder break, so those letters
    // break the path even where they fit.
    std::string encoded(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(codePage, WC_NO_BEST_FIT_CHARS, wide.data(), wideLength, encoded.data(), length, nullptr,
                        nullptr);
    for (size_t i = 0; i + 1 < encoded.size(); ++i)
    {
        if (IsDBCSLeadByteEx(codePage, static_cast<BYTE>(encoded[i])))
        {
            if (encoded[i + 1] == '\\')
            {
                return false;
            }
            ++i;
        }
    }
    return true;
#else
    (void)utf8Path;
    (void)codePage;
    return true;
#endif
}

bool ToolsReadAnyPath(const std::string& linkerPath)
{
#ifdef _WIN32
    std::wstring wide(linkerPath.size() + 1, L'\0');
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, linkerPath.c_str(), -1, wide.data(), static_cast<int>(wide.size()));
    if (length <= 0)
    {
        return false;
    }
    wide.resize(static_cast<size_t>(length) - 1);

    // A bare name is looked up the way the build would find it.
    wchar_t found[MAX_PATH] = {};
    if (wide.find_first_of(L"\\/") == std::wstring::npos &&
        SearchPathW(nullptr, wide.c_str(), L".exe", MAX_PATH, found, nullptr) > 0)
    {
        wide = found;
    }

    const HMODULE module = LoadLibraryExW(wide.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (!module)
    {
        return false;
    }
    bool utf8 = false;
    if (const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24)))
    {
        const HGLOBAL loaded = LoadResource(module, resource);
        const char* text = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
        if (text)
        {
            const std::string_view manifest(text, SizeofResource(module, resource));
            const size_t setting = manifest.find("activeCodePage");
            utf8 = setting != std::string_view::npos && manifest.find("UTF-8", setting) != std::string_view::npos;
        }
    }
    FreeLibrary(module);
    return utf8;
#else
    (void)linkerPath;
    return true;
#endif
}

bool FitsSystemCodePage(const std::string& utf8Path)
{
#ifdef _WIN32
    return FitsCodePage(utf8Path, SystemCodePage());
#else
    (void)utf8Path;
    return true;
#endif
}

bool IsTemporaryFolder(const std::string& path)
{
    if (path.empty())
    {
        return false;
    }
    const std::string lowered = Lower(Slashed(path)) + "/";
    if (Has(lowered, "/appdata/local/temp/"))
    {
        return true;
    }
    std::error_code ec;
    const fs::path temp = fs::temp_directory_path(ec);
    if (ec || temp.empty())
    {
        return false;
    }
    const std::u8string tempText = temp.generic_u8string();
    std::string tempLowered = Lower(std::string(tempText.begin(), tempText.end()));
    if (tempLowered.empty())
    {
        return false;
    }
    if (tempLowered.back() != '/')
    {
        tempLowered += '/';
    }
    return lowered.rfind(tempLowered, 0) == 0;
}

BuildHelp CheckDevicePlace(const std::string& projectPath, const std::string& builderName, bool buildsInAnyFolder,
                           const std::vector<std::string>& toolFolders)
{
    if (buildsInAnyFolder)
    {
        return {};
    }
    // Their own folders first: moving the project would not help there.
    for (const std::string& folder : toolFolders)
    {
        if (!folder.empty() && !FitsSystemCodePage(folder))
        {
            return Help(Say(TrMark("%s cannot build on this computer: its tools cannot read the letters in %s."),
                            { builderName, folder }),
                        Say(TrMark("This is a limit of those tools, not of Deki or of your project. Windows' "
                                   "option 'Use Unicode UTF-8 for worldwide language support', in the region "
                                   "settings, lets them read it.")));
        }
    }
    if (FitsSystemCodePage(projectPath))
    {
        return {};
    }
    return Help(Say(TrMark("%s cannot build from this folder: its tools cannot read the letters in %s."),
                    { builderName, projectPath }),
                Say(TrMark("This is a limit of those tools, not of Deki or of your project. To build for this "
                           "platform, use a copy of the project in a folder with English letters only, such "
                           "as %s."),
                    { SuggestedFolder(LastFolder(projectPath)) }));
}

BuildHelp CheckDevicePathLength(const std::string& projectPath, const std::string& builderName, size_t longestPath,
                                bool longPathsOn)
{
#ifdef _WIN32
    if (longPathsOn || longestPath <= kWindowsPathLimit)
    {
        return {};
    }
    return Help(Say(TrMark("%s may not build from this folder: its build makes paths of about %s characters, and "
                           "Windows stops most programs at 260."),
                    { builderName, std::to_string(longestPath) }),
                Say(TrMark("Turning on Windows' 'Enable Win32 long paths' option lets them through. Otherwise, if "
                           "the build fails on a path that is too long, build from a copy of the project in a "
                           "shorter folder, such as %s."),
                    { SuggestedFolder(LastFolder(projectPath)) }));
#else
    (void)projectPath;
    (void)builderName;
    (void)longestPath;
    (void)longPathsOn;
    return {};
#endif
}

bool LongPathsOn()
{
#ifdef _WIN32
    DWORD value = 0;
    DWORD size = sizeof(value);
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem", L"LongPathsEnabled",
                        RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS &&
           value != 0;
#else
    return true;
#endif
}

std::vector<BuildHelp> CheckEditorPlace(const BuildPlace& place)
{
    std::vector<BuildHelp> found;
    if (IsTemporaryFolder(place.editorDir))
    {
        found.push_back(
            Help(Say(TrMark("Deki is running from a temporary folder, as it does when started from inside the ZIP.")),
                 Say(TrMark("Extract the whole ZIP to a folder of its own, then start DekiEditor from there."))));
    }
    else if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.editorDir))
    {
        found.push_back(
            Help(Say(TrMark("Deki's own folder has letters the build tools cannot read: %s."), { place.editorDir }),
                 Say(TrMark("Move the Deki folder to one with English letters only, such as %s."),
                     { SuggestedFolder("editor") })));
    }
    return found;
}

std::vector<BuildHelp> CheckBuildPlace(const BuildPlace& place)
{
    std::vector<BuildHelp> found = CheckEditorPlace(place);
    const std::string suggested = SuggestedFolder(LastFolder(place.projectPath));

    if (IsTemporaryFolder(place.projectPath))
    {
        found.push_back(Help(Say(TrMark("This project is in a temporary folder, which Windows empties.")),
                             Say(TrMark("Move the project's folder to %s and open it from there."), { suggested })));
    }
    else if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.projectPath))
    {
        found.push_back(Help(
            Say(TrMark("The project's folder has letters the build tools cannot read: %s."), { place.projectPath }),
            Say(TrMark("Move the project's folder to one with English letters only, such as %s, "
                       "and open it from there."),
                { suggested })));
    }

#ifdef _WIN32
    if (place.projectPath.size() + kBuildTreeDepth > kWindowsPathLimit)
    {
        found.push_back(
            Help(Say(TrMark("The project's folder is too deep for the build tools: its path is %s characters long."),
                     { std::to_string(place.projectPath.size()) }),
                 Say(TrMark("Move the project's folder nearer the drive's start, such as %s."), { suggested })));
    }
#endif

    std::error_code ec;
    const fs::path project = PathOf(place.projectPath);
    if (!place.projectPath.empty() && fs::is_directory(project, ec))
    {
        const fs::space_info space = fs::space(project, ec);
        if (!ec && space.available < kBuildDiskSpace)
        {
            found.push_back(Help(Say(TrMark("The disk this project is on is nearly full: %s MB free."),
                                     { std::to_string(space.available / (1024 * 1024)) }),
                                 Say(TrMark("A build needs about 2 GB. Free some space, then build again."))));
        }

        const fs::path probe = project / ".deki-write-check";
        bool written = false;
        {
            std::ofstream file(probe, std::ios::binary | std::ios::trunc);
            written = file.good();
        }
        fs::remove(probe, ec);
        if (!written)
        {
            found.push_back(Help(Say(TrMark("Deki cannot write in the project's folder.")),
                                 Say(TrMark("Move the project out of a protected folder (Program Files, a read-only "
                                            "or network drive) to %s."),
                                     { suggested })));
        }
    }
    return found;
}

BuildHelp ExplainBuildFailure(const std::string& output, const BuildPlace& place)
{
    const std::string suggested = SuggestedFolder(LastFolder(place.projectPath));
    const BuildKind kind = place.kind;

    if (Has(output, "[BUILD TIMEOUT"))
    {
        return Help(Say(TrMark("The build took too long and was stopped.")),
                    Say(TrMark("Build again. If it happens every time, an antivirus checking the project's folder "
                               "is the usual cause: add the folder to its exceptions.")));
    }
    if (HasAny(output, { "No space left on device", "not enough space on the disk", "There is not enough space" }))
    {
        return Help(Say(TrMark("The disk is full, so the build could not write its files.")),
                    Say(TrMark("Free some space (a build needs about 2 GB), then build again.")));
    }
    if (HasAny(output, { "out of memory", "virtual memory exhausted", "Cannot allocate memory", "std::bad_alloc" }))
    {
        return Help(Say(TrMark("The computer ran out of memory while building.")),
                    Say(TrMark("Close other programs, then build again.")));
    }

    // Sending a built game to a board fails for its own reasons, none of
    // them the code's.
    if (kind == BuildKind::Deploy)
    {
        if (HasAny(output, { "PermissionError", "Access is denied", "Resource busy", "could not open port",
                             "being used by another process", "Permission denied" }))
        {
            return Help(Say(TrMark("The board's port is in use by another program.")),
                        Say(TrMark("Close the Serial Monitor and any other program that talks to the board, then "
                                   "try again.")));
        }
        if (HasAny(output, { "Failed to connect", "No serial data received", "Timed out waiting for packet",
                             "No serial ports found", "no device found" }))
        {
            return Help(Say(TrMark("The board did not answer.")),
                        Say(TrMark("Check that it is plugged in with a cable that carries data (some only charge) "
                                   "and that the right port is chosen. If the board has a BOOT button, hold it "
                                   "while it starts, then try again.")));
        }
        if (output.find_first_not_of(" \t\r\n") == std::string::npos)
        {
            return {};
        }
        return Help(Say(TrMark("The game could not be sent or started.")),
                    Say(TrMark("If it goes to a board, unplug the board, plug it in again, then try again.")) +
                        SendReport());
    }

    // Before any message about a file not found: with such a folder every
    // path reaches the compiler and the linker as question marks.
    if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.projectPath))
    {
        return Help(
            Say(TrMark("The project's folder has letters the build tools cannot read: %s."), { place.projectPath }),
            Say(TrMark("Move the project's folder to one with English letters only, such as %s, and open "
                       "it from there."),
                { suggested }));
    }
    if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.editorDir))
    {
        return Help(Say(TrMark("Deki's own folder has letters the build tools cannot read: %s."), { place.editorDir }),
                    Say(TrMark("Move the Deki folder to one with English letters only, such as %s."),
                        { SuggestedFolder("editor") }));
    }

    if (HasAny(output, { "File name too long", "Filename too long", "filename or extension is too long" }))
    {
        return Help(Say(TrMark("A file's path is too long for the build tools.")),
                    Say(TrMark("Move the project's folder nearer the drive's start, such as %s."), { suggested }));
    }

    // A game too big for the board says so at the very end of the build.
    if (kind == BuildKind::Device &&
        HasAny(output, { "overflowed by", "will not fit in region", "app partition is too small", "is too large for",
                         "does not fit in" }))
    {
        return Help(Say(TrMark("The game is too big for this board.")),
                    Say(TrMark("Use fewer or smaller assets, turn off package features the game does not use, or "
                               "pick a board with more memory.")));
    }

    if (HasAny(output, { "Permission denied", "Access is denied", "being used by another process" }))
    {
        return Help(
            Say(TrMark("A file could not be written: another program has it open, or the folder is protected.")),
            Say(TrMark("Stop the running game and close a second Deki on this project, then build again. Keep the "
                       "project out of Program Files; an antivirus can also be what holds the file.")));
    }
    if (HasAny(output,
               { "Could not resolve host", "Failed to connect to", "unable to access 'https", "Connection timed out" }))
    {
        return Help(Say(TrMark("A download failed: Deki could not reach the internet.")),
                    Say(TrMark("Check the connection, then build again.")));
    }
    if (kind == BuildKind::Device &&
        HasAny(output, { "is not recognized as an internal or external command", "command not found", "No module named",
                         "IDF_PATH", "No such file or directory: 'idf.py'" }))
    {
        return Help(Say(TrMark("A build tool this board needs is missing or did not start.")),
                    Say(TrMark("Install the board's tools again from the Build panel, then build again.")) +
                        SendReport());
    }
    if (HasAny(output, { "is not a full path to an existing compiler tool", "No CMAKE_CXX_COMPILER could be found",
                         "No CMAKE_C_COMPILER could be found", "is not able to compile a simple test program",
                         "unable to find a build program corresponding to" }))
    {
        if (kind == BuildKind::Device)
        {
            return Help(Say(TrMark("A build tool this board needs is missing or did not start.")),
                        Say(TrMark("Install the board's tools again from the Build panel, then build again.")) +
                            SendReport());
        }
        return Help(Say(TrMark("Deki's build tools are missing or did not start.")),
                    Say(TrMark("Extract the whole Deki ZIP again into a new folder and start it from there. An "
                               "antivirus that removed a file from it is the other cause.")) +
                        SendReport());
    }
    if (HasAny(output, { "rebuilding 'build.ninja': subcommand failed", "not a CMake build directory",
                         "could not find CMAKE_GENERATOR in Cache" }))
    {
        return Help(Say(TrMark("The project's build folder is damaged, and setting it up again did not work.")),
                    StartOver(kind) + SendReport());
    }

    const Said fixOwn = kind == BuildKind::Code ? Say(TrMark("Fix it and save the file: Deki builds again by itself."))
                                                : Say(TrMark("Fix it, then build again."));

    const FirstError first = FindFirstError(output);
    if (first.line.empty() || IsLinkerProgram(first.file))
    {
        // No file failed to compile: the failure is in putting the compiled
        // code together, in setting the build up, or unknown.
        const std::string symbol = MissingSymbol(output);
        if (!symbol.empty())
        {
            return Help(Say(TrMark("The code uses %s, but nothing provides it."), { symbol }),
                        Say(TrMark("If it is yours, check that it is written out in a .cpp file under the same "
                                   "name. If it comes from a package, check that the package is installed "
                                   "(Package Manager).")),
                        true);
        }
        if (Has(output, "CMake Error"))
        {
            return Help(Say(TrMark("Deki could not set up this project's build. This is not an error in your code.")),
                        StartOver(kind) + SendReport());
        }
        if (output.find_first_not_of(" \t\r\n") == std::string::npos)
        {
            return {};
        }
        return Help(Say(TrMark("The build failed for a reason Deki does not recognise.")),
                    StartOver(kind) + SendReport());
    }
    const std::string package = PackageOf(first.file);
    const std::string missing = MissingInclude(first.line);
    if (!package.empty())
    {
        if (!missing.empty())
        {
            return Help(Say(TrMark("The package %s needs a file that was not found: %s."), { package, missing }),
                        Say(TrMark("Update Deki and the package to their newest versions (Package Manager), then "
                                   "build again.")) +
                            SendReport());
        }
        return Help(Say(TrMark("The package %s does not build with this version of Deki."), { package }),
                    Say(TrMark("Update the package, or Deki, so the two match (Package Manager), then build "
                               "again.")) +
                        SendReport());
    }
    const std::string where = FileAndLine(first.file, first.lineNumber);
    if (!IsProjectFile(first.file, place.projectPath))
    {
        return Help(
            Say(TrMark("A file outside the project did not build: %s. This is not an error in your code."), { where }),
            Say(TrMark("Update Deki to its newest version, then build again.")) + SendReport());
    }
    if (!missing.empty())
    {
        return Help(Say(TrMark("Your code includes %s, which was not found (%s)."), { missing, where }),
                    Say(TrMark("Check the name's spelling. If the file belongs to a package, install that package "
                               "in the Package Manager.")),
                    true);
    }
    return Help(Say(TrMark("Your code has an error in %s: %s."), { where, first.message }), fixOwn, true);
}

}  // namespace DekiEditor
