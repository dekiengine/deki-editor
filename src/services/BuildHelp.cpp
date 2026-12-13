#include "BuildHelp.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>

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
            where = where.substr(0, colon);
        }
        const size_t first = where.find_first_not_of(" \t");
        return { first == std::string::npos ? std::string() : where.substr(first), line };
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

const char* kSendReport = "If it stays, send a problem report: Help > Save a Problem Report.";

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
    return length > 0 && !replaced;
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

std::vector<BuildHelp> CheckBuildPlace(const BuildPlace& place)
{
    std::vector<BuildHelp> found;
    const std::string suggested = SuggestedFolder(LastFolder(place.projectPath));

    if (IsTemporaryFolder(place.editorDir))
    {
        found.push_back({ "Deki is running from a temporary folder, as it does when started from inside the ZIP.",
                          "Extract the whole ZIP to a folder of its own, then start DekiEditor from there." });
    }
    else if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.editorDir))
    {
        found.push_back(
            { "Deki's own folder has letters the build tools cannot read: " + place.editorDir + ".",
              "Move the Deki folder to one with English letters only, such as " + SuggestedFolder("editor") + "." });
    }

    if (IsTemporaryFolder(place.projectPath))
    {
        found.push_back({ "This project is in a temporary folder, which Windows empties.",
                          "Move the project's folder to " + suggested + " and open it from there." });
    }
    else if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.projectPath))
    {
        found.push_back({ "The project's folder has letters the build tools cannot read: " + place.projectPath + ".",
                          "Move the project's folder to one with English letters only, such as " + suggested +
                              ", and open it from there." });
    }

#ifdef _WIN32
    if (place.projectPath.size() + kBuildTreeDepth > kWindowsPathLimit)
    {
        found.push_back({ "The project's folder is too deep for the build tools: its path is " +
                              std::to_string(place.projectPath.size()) + " characters long.",
                          "Move the project's folder nearer the drive's start, such as " + suggested + "." });
    }
#endif

    std::error_code ec;
    const fs::path project = PathOf(place.projectPath);
    if (!place.projectPath.empty() && fs::is_directory(project, ec))
    {
        const fs::space_info space = fs::space(project, ec);
        if (!ec && space.available < kBuildDiskSpace)
        {
            found.push_back({ "The disk this project is on is nearly full: " +
                                  std::to_string(space.available / (1024 * 1024)) + " MB free.",
                              "A build needs about 2 GB. Free some space, then build again." });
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
            found.push_back({ "Deki cannot write in the project's folder.",
                              "Move the project out of a protected folder (Program Files, a read-only or network "
                              "drive) to " +
                                  suggested + "." });
        }
    }
    return found;
}

BuildHelp ExplainBuildFailure(const std::string& output, const BuildPlace& place)
{
    const std::string suggested = SuggestedFolder(LastFolder(place.projectPath));

    if (Has(output, "[BUILD TIMEOUT"))
    {
        return { "The build took too long and was stopped.",
                 "Build again. If it happens every time, an antivirus checking the project's folder is the usual "
                 "cause: add the folder to its exceptions." };
    }
    if (HasAny(output, { "No space left on device", "not enough space on the disk", "There is not enough space" }))
    {
        return { "The disk is full, so the build could not write its files.",
                 "Free some space (a build needs about 2 GB), then build again." };
    }
    if (HasAny(output, { "out of memory", "virtual memory exhausted", "Cannot allocate memory", "std::bad_alloc" }))
    {
        return { "The computer ran out of memory while building.", "Close other programs, then build again." };
    }

    // Before any message about a file not found: with such a folder every
    // path reaches the compiler and the linker as question marks.
    if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.projectPath))
    {
        return { "The project's folder has letters the build tools cannot read: " + place.projectPath + ".",
                 "Move the project's folder to one with English letters only, such as " + suggested +
                     ", and open it from there." };
    }
    if (!place.toolsReadAnyPath && !FitsSystemCodePage(place.editorDir))
    {
        return { "Deki's own folder has letters the build tools cannot read: " + place.editorDir + ".",
                 "Move the Deki folder to one with English letters only, such as " + SuggestedFolder("editor") + "." };
    }

    if (HasAny(output, { "File name too long", "Filename too long", "filename or extension is too long" }))
    {
        return { "A file's path is too long for the build tools.",
                 "Move the project's folder nearer the drive's start, such as " + suggested + "." };
    }
    if (HasAny(output, { "Permission denied", "Access is denied", "being used by another process" }))
    {
        return { "A file could not be written: another program has it open, or the folder is protected.",
                 "Stop the running game and close a second Deki on this project, then build again. Keep the "
                 "project out of Program Files; an antivirus can also be what holds the file." };
    }
    if (HasAny(output,
               { "Could not resolve host", "Failed to connect to", "unable to access 'https", "Connection timed out" }))
    {
        return { "A download failed: Deki could not reach the internet.", "Check the connection, then build again." };
    }
    if (HasAny(output, { "is not a full path to an existing compiler tool", "No CMAKE_CXX_COMPILER could be found",
                         "No CMAKE_C_COMPILER could be found", "is not able to compile a simple test program",
                         "unable to find a build program corresponding to" }))
    {
        return { "Deki's build tools are missing or did not start.",
                 std::string("Extract the whole Deki ZIP again into a new folder and start it from there. An "
                             "antivirus that removed a file from it is the other cause. ") +
                     kSendReport };
    }
    if (HasAny(output, { "rebuilding 'build.ninja': subcommand failed", "not a CMake build directory",
                         "could not find CMAKE_GENERATOR in Cache" }))
    {
        return { "The project's build folder is damaged, and setting it up again did not work.",
                 std::string("Use Edit > Maintenance > Full Clean, then build again. ") + kSendReport };
    }

    const FirstError first = FindFirstError(output);
    if (first.line.empty())
    {
        return {};
    }
    const std::string package = PackageOf(first.file);
    const std::string missing = MissingInclude(first.line);
    if (!package.empty())
    {
        if (!missing.empty())
        {
            return { "The package " + package + " needs a file that was not found: " + missing + ".",
                     std::string("Update Deki and the package to their newest versions (Packages window), then "
                                 "build again. ") +
                         kSendReport };
        }
        return { "The package " + package + " does not build with this version of Deki.",
                 std::string("Update the package, or Deki, so the two match (Packages window), then build again. ") +
                     kSendReport };
    }
    if (!missing.empty())
    {
        return { "Your code includes " + missing + ", which was not found.",
                 "Check the name's spelling. If the file belongs to a package, install that package in the "
                 "Packages window." };
    }
    return {};
}

}  // namespace DekiEditor
