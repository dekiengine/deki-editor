#include "ProblemReport.h"

#include "EditorLogFile.h"
#include "EditorVersion.h"

#include <deki-editor/BundledToolchain.h>
#include <deki-editor/EditorPaths.h>
#include <deki-editor/EditorSettings.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif

#ifndef DEKI_EDITOR_CXX_COMPILER
#define DEKI_EDITOR_CXX_COMPILER "unknown"
#endif

namespace fs = std::filesystem;

namespace DekiEditor
{

namespace
{

// The cap on one file in a report. The editor log rotates at 16 MB, so it
// always fits; a bigger file, like a long CMake configure log, keeps its end,
// where the failure is.
constexpr size_t kMaxFileBytes = 24u * 1024u * 1024u;

// Paths are UTF-8 everywhere in the editor. Built from a u8string they stay
// right in a process without the UTF-8 code page too (the tests).
fs::path Utf8Path(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string PathText(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

uint32_t ZipCrc32(const std::string& data)
{
    static const std::array<uint32_t, 256> table = []
    {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
            {
                c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (const char ch : data)
    {
        crc = table[(crc ^ static_cast<uint8_t>(ch)) & 0xFFu] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

void Put16(std::string& out, uint32_t v)
{
    out.push_back(static_cast<char>(v & 0xFF));
    out.push_back(static_cast<char>((v >> 8) & 0xFF));
}

void Put32(std::string& out, uint32_t v)
{
    Put16(out, v & 0xFFFF);
    Put16(out, v >> 16);
}

// Reads a whole file, or its last kMaxFileBytes. False when it cannot be read.
bool ReadFileCapped(const fs::path& path, std::string& data)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0)
    {
        return false;
    }
    std::streamoff start = 0;
    std::string head;
    if (static_cast<uint64_t>(size) > kMaxFileBytes)
    {
        start = size - static_cast<std::streamoff>(kMaxFileBytes);
        head = "[the first " + std::to_string(start) + " bytes left out]\n";
    }
    in.seekg(start);
    data.assign(static_cast<size_t>(size - start), '\0');
    in.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(in.gcount()));
    data.insert(0, head);
    return true;
}

void AddFile(std::vector<ZipEntry>& entries, const fs::path& path, const std::string& name)
{
    std::error_code ec;
    if (!fs::is_regular_file(path, ec))
    {
        return;
    }
    ZipEntry entry;
    entry.name = name;
    if (ReadFileCapped(path, entry.data))
    {
        entries.push_back(std::move(entry));
    }
}

std::string EnvText(const char* name)
{
#ifdef _WIN32
    std::wstring wide(name, name + std::strlen(name));
    const DWORD n = GetEnvironmentVariableW(wide.c_str(), nullptr, 0);
    if (n == 0)
    {
        return {};
    }
    std::wstring value(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(wide.c_str(), value.data(), n);
    value.resize(got);
    return PathText(fs::path(value));
#else
    const char* value = std::getenv(name);
    return value ? value : "";
#endif
}

// Where `tool` is found on PATH, or empty: the editor runs bare names
// (cmake, git), so what the PATH holds is what it gets.
std::string FindOnPath(const std::string& tool)
{
#ifdef _WIN32
    const char separator = ';';
    const std::vector<std::string> suffixes = { ".exe", ".cmd", ".bat" };
#else
    const char separator = ':';
    const std::vector<std::string> suffixes = { "" };
#endif
    std::stringstream path(EnvText("PATH"));
    std::string dir;
    while (std::getline(path, dir, separator))
    {
        if (dir.empty())
        {
            continue;
        }
        for (const std::string& suffix : suffixes)
        {
            const fs::path candidate = Utf8Path(dir) / Utf8Path(tool + suffix);
            std::error_code ec;
            if (fs::is_regular_file(candidate, ec))
            {
                return PathText(candidate);
            }
        }
    }
    return {};
}

bool IsAscii(const std::string& text)
{
    return std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

// Characters, not bytes: the 260 limit Windows puts on a path counts UTF-16
// units, which for the letters a folder name uses is one per character.
size_t CharCount(const std::string& utf8)
{
    return static_cast<size_t>(
        std::count_if(utf8.begin(), utf8.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

std::string Megabytes(uint64_t bytes)
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return buf;
}

#ifdef _WIN32
std::string RegistryText(HKEY root, const wchar_t* key, const wchar_t* value)
{
    wchar_t buf[512];
    DWORD size = sizeof(buf);
    if (RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
    {
        return {};
    }
    return PathText(fs::path(std::wstring(buf)));
}

std::string RegistryNumber(HKEY root, const wchar_t* key, const wchar_t* value)
{
    DWORD number = 0;
    DWORD size = sizeof(number);
    if (RegGetValueW(root, key, value, RRF_RT_REG_DWORD, nullptr, &number, &size) != ERROR_SUCCESS)
    {
        return "not set";
    }
    return std::to_string(number);
}
#endif

void DescribeMachine(std::ostringstream& out)
{
#ifdef _WIN32
    const wchar_t* versionKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::string product = RegistryText(HKEY_LOCAL_MACHINE, versionKey, L"ProductName");
    const std::string build = RegistryText(HKEY_LOCAL_MACHINE, versionKey, L"CurrentBuild");
    // Windows 11 still names itself Windows 10 there; its builds start at 22000.
    if (product.starts_with("Windows 10") && std::atoi(build.c_str()) >= 22000)
    {
        product.replace(0, 10, "Windows 11");
    }
    out << "System: " << product << " " << RegistryText(HKEY_LOCAL_MACHINE, versionKey, L"DisplayVersion") << " (build "
        << build << "." << RegistryNumber(HKEY_LOCAL_MACHINE, versionKey, L"UBR") << ")\n";
    wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH) > 0)
    {
        out << "Language: " << PathText(fs::path(std::wstring(locale))) << "\n";
    }
    out << "Code page: " << GetACP() << " (console " << GetOEMCP() << ")\n";
    out << "Long paths enabled: "
        << RegistryNumber(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem", L"LongPathsEnabled")
        << "\n";
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
    {
        out << "Memory: " << Megabytes(memory.ullTotalPhys) << ", " << Megabytes(memory.ullAvailPhys) << " free\n";
    }
#else
    utsname name{};
    if (uname(&name) == 0)
    {
        out << "System: " << name.sysname << " " << name.release << " " << name.machine << "\n";
    }
    out << "Language: " << EnvText("LANG") << "\n";
#endif
    out << "Processors: " << std::thread::hardware_concurrency() << "\n";
}

void DescribeTools(std::ostringstream& out)
{
    out << "\n== Tools ==\n";
    // The folder is hidden in the report; how long it is and what letters it
    // has are what a build depends on.
    const std::string editorDir = EditorPaths::GetExecutableDir();
    out << "Editor folder: " << editorDir << " (" << CharCount(editorDir) << " characters"
        << (IsAscii(editorDir) ? "" : ", with letters outside English") << ")\n";
    out << "Bundled toolchain: " << (HasBundledToolchain() ? BundledToolchainDir() : std::string("none")) << "\n";
    out << "Toolchain bin: " << ToolchainBinDir() << "\n";
    out << "Project C++ compiler: " << ProjectCxxCompiler() << "\n";
    for (const char* tool : { "cmake", "ninja", "g++", "gcc", "git", "python", "python3" })
    {
        const std::string found = FindOnPath(tool);
        out << "  " << tool << " on PATH: " << (found.empty() ? std::string("no") : found) << "\n";
    }
    // Not the PATH itself: it lists every program installed. The tools above
    // are what the editor takes from it.
#ifdef _WIN32
    const char separator = ';';
#else
    const char separator = ':';
#endif
    const std::string pathList = EnvText("PATH");
    const size_t folders = pathList.empty() ? 0 : std::count(pathList.begin(), pathList.end(), separator) + 1;
    out << "PATH folders: " << folders << "\n";
}

// generated/, two levels down, with the size of each file: whether the build
// folder, its CMakeCache.txt and a lock are there is what most build reports
// turn on.
void ListFolder(std::ostringstream& out, const fs::path& dir, int depth, const std::string& indent)
{
    std::error_code ec;
    std::vector<fs::directory_entry> children;
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec))
    {
        children.push_back(e);
    }
    std::sort(children.begin(), children.end(),
              [](const fs::directory_entry& a, const fs::directory_entry& b) { return a.path() < b.path(); });
    size_t shown = 0;
    for (const fs::directory_entry& e : children)
    {
        if (++shown > 60)
        {
            out << indent << "... " << (children.size() - 60) << " more\n";
            break;
        }
        const std::string name = PathText(e.path().filename());
        if (e.is_directory(ec))
        {
            out << indent << name << "/\n";
            if (depth > 1)
            {
                ListFolder(out, e.path(), depth - 1, indent + "  ");
            }
        }
        else
        {
            out << indent << name << " (" << e.file_size(ec) << " bytes)\n";
        }
    }
}

// The longest path under `dir`, in characters, against Windows' 260 without
// long paths; capped at a number of entries so a huge build stays quick.
void LongestPath(const fs::path& dir, size_t& longest, std::string& which)
{
    std::error_code ec;
    size_t seen = 0;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         it != end && seen < 200000; it.increment(ec), ++seen)
    {
        if (ec)
        {
            break;
        }
        const std::string text = PathText(it->path());
        const size_t n = CharCount(text);
        if (n > longest)
        {
            longest = n;
            which = text;
        }
    }
}

void DescribeProject(std::ostringstream& out, const std::string& projectPath)
{
    out << "\n== Project ==\n";
    if (projectPath.empty())
    {
        out << "No project open.\n";
        return;
    }
    const fs::path root = Utf8Path(projectPath);
    out << "Folder: " << projectPath << "\n";
    out << "Folder length: " << CharCount(projectPath) << " characters"
        << (IsAscii(projectPath) ? "" : ", with letters outside English") << "\n";
    std::error_code ec;
    const fs::space_info space = fs::space(root, ec);
    if (!ec)
    {
        out << "Free space: " << Megabytes(space.available) << "\n";
    }
    const fs::path absolute = fs::absolute(root, ec);
    out << "Drive: " << PathText(absolute.root_name());
#ifdef _WIN32
    switch (GetDriveTypeW(absolute.root_path().wstring().c_str()))
    {
        case DRIVE_REMOTE: out << " (network)"; break;
        case DRIVE_REMOVABLE: out << " (removable)"; break;
        case DRIVE_FIXED: out << " (fixed)"; break;
        default: break;
    }
#endif
    out << "\n";
    out << "Is a git checkout: " << (fs::exists(root / ".git", ec) ? "yes" : "no") << "\n";
    const fs::path generated = root / "generated";
    out << "generated/build/CMakeCache.txt: "
        << (fs::exists(generated / "build" / "CMakeCache.txt", ec) ? "present" : "missing") << "\n";
    size_t longest = 0;
    std::string which;
    LongestPath(root, longest, which);
    out << "Longest path: " << longest << " characters" << (longest >= 260 ? " (over Windows' 260 limit)" : "")
        << "\n  " << which << "\n";
    if (fs::is_directory(generated, ec))
    {
        out << "\ngenerated/\n";
        ListFolder(out, generated, 2, "  ");
    }
}

// --- Scrubbing -------------------------------------------------------------

char LowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::string LowerText(const std::string& text)
{
    std::string out(text);
    for (char& c : out)
    {
        c = LowerAscii(c);
    }
    return out;
}

bool IsLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool IsHex(char c)
{
    return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// Letters, digits, '_', and every byte of a letter outside English.
bool IsWordByte(char c)
{
    return IsLetter(c) || IsDigit(c) || c == '_' || static_cast<unsigned char>(c) >= 0x80;
}

// Where a value written without quotes ends.
bool IsValueEnd(char c)
{
    switch (c)
    {
        case ' ':
        case '\t':
        case '\r':
        case '\n':
        case '"':
        case '\'':
        case ',':
        case ';':
        case '&':
        case '}':
        case ']':
        case ')':
        case '<':
        case '>': return true;
        default: return false;
    }
}

bool IsUrlEnd(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '"' || c == '\'' || c == '<' || c == '>' ||
           c == ')' || c == ']' || c == '}' || c == ',' || c == '`';
}

// Every `needle` in `text`, case ignored for English letters, replaced by
// `replacement`; with `wholeWord`, only where no letter or digit touches it,
// and with `wordStart` false, only where none follows it.
std::string ReplaceAll(const std::string& text, const std::string& needle, const std::string& replacement,
                       bool wholeWord, bool wordStart = true)
{
    if (needle.empty() || text.size() < needle.size())
    {
        return text;
    }
    const std::string lowText = LowerText(text);
    const std::string lowNeedle = LowerText(needle);
    std::string out;
    out.reserve(text.size());
    size_t from = 0;
    size_t at = lowText.find(lowNeedle);
    while (at != std::string::npos)
    {
        const size_t end = at + needle.size();
        const bool before = !wordStart || at == 0 || !IsWordByte(text[at - 1]) || !IsWordByte(needle.front());
        const bool after = end >= text.size() || !IsWordByte(text[end]) || !IsWordByte(needle.back());
        if (!wholeWord || (before && after))
        {
            out.append(text, from, at - from);
            out += replacement;
            from = end;
            at = lowText.find(lowNeedle, end);
        }
        else
        {
            at = lowText.find(lowNeedle, at + 1);
        }
    }
    out.append(text, from, std::string::npos);
    return out;
}

// `text` with each [begin, end) span replaced by `replacement`; spans that
// overlap are merged.
std::string ReplaceSpans(const std::string& text, std::vector<std::pair<size_t, size_t>> spans,
                         const std::string& replacement)
{
    if (spans.empty())
    {
        return text;
    }
    std::sort(spans.begin(), spans.end());
    std::string out;
    out.reserve(text.size());
    size_t from = 0;
    for (size_t i = 0; i < spans.size();)
    {
        size_t begin = spans[i].first;
        size_t end = spans[i].second;
        for (++i; i < spans.size() && spans[i].first <= end; ++i)
        {
            end = std::max(end, spans[i].second);
        }
        if (begin < from)
        {
            begin = from;
        }
        out.append(text, from, begin - from);
        out += replacement;
        from = end;
    }
    out.append(text, from, std::string::npos);
    return out;
}

// `text` with each letter outside English written as JSON writes it
// (Γ), as CMake's configure log does.
std::string UnicodeEscaped(const std::string& text)
{
    std::string out;
    for (size_t i = 0; i < text.size();)
    {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80)
        {
            out += text[i++];
            continue;
        }
        const size_t length = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        uint32_t code = c & (length == 4 ? 0x07 : length == 3 ? 0x0F : 0x1F);
        for (size_t k = 1; k < length && i + k < text.size(); ++k)
        {
            code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        }
        i += length;
        auto unit = [&out](uint32_t u)
        {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(u));
            out += buf;
        };
        if (code > 0xFFFF)
        {
            code -= 0x10000;
            unit(0xD800 + (code >> 10));
            unit(0xDC00 + (code & 0x3FF));
        }
        else
        {
            unit(code);
        }
    }
    return out;
}

// The ways text can spell a path: with \, with /, with \\ as JSON and CMake's
// logs escape it, with letters outside English as \u escapes, and with the
// drive's colon as _ as ninja names object files after a source's path. The
// longest first, so a shorter one cannot cut into it.
std::vector<std::string> PathSpellings(std::string path)
{
    while (path.size() > 1 && (path.back() == '/' || path.back() == '\\'))
    {
        path.pop_back();
    }
    std::string forward = path;
    std::replace(forward.begin(), forward.end(), '\\', '/');
    std::string back = path;
    std::replace(back.begin(), back.end(), '/', '\\');
    std::string escaped;
    for (const char c : back)
    {
        escaped += c;
        if (c == '\\')
        {
            escaped += '\\';
        }
    }
    std::vector<std::string> spellings = { escaped, back, forward };
    if (!IsAscii(path))
    {
        spellings.push_back(UnicodeEscaped(escaped));
        spellings.push_back(UnicodeEscaped(forward));
    }
    if (path.size() > 2 && path[1] == ':')
    {
        for (std::string drive : { back, forward })
        {
            drive[1] = '_';
            spellings.push_back(drive);
        }
    }
    std::sort(spellings.begin(), spellings.end(),
              [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
    return spellings;
}

std::string HidePath(std::string text, const std::string& path, const std::string& replacement)
{
    // A drive or a root alone ("C:\", "/") would hide every path.
    if (path.size() < 4)
    {
        return text;
    }
    // A path can be glued to a compiler flag (-LD:/...), so only its end has
    // to be the end of a name.
    for (const std::string& spelling : PathSpellings(path))
    {
        text = ReplaceAll(text, spelling, replacement, true, false);
    }
    return text;
}

// Names too common to be anyone's, which hiding would only blank out of the
// logs.
bool IsCommonName(const std::string& name)
{
    static const char* const kCommon[] = {
        "admin",   "administrator", "app",    "build", "computer", "default",   "deki",  "demo", "desktop", "dev",
        "example", "game",          "guest",  "home",  "laptop",   "localhost", "main",  "new",  "owner",   "pc",
        "project", "projects",      "public", "root",  "sample",   "test",      "tests", "user", "users"
    };
    const std::string low = LowerText(name);
    return name.size() < 2 ||
           std::any_of(std::begin(kCommon), std::end(kCommon), [&](const char* common) { return low == common; });
}

std::string HideNames(std::string text, const std::vector<std::string>& names, const std::string& replacement)
{
    std::vector<std::string> sorted(names);
    std::sort(sorted.begin(), sorted.end(),
              [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
    for (const std::string& name : sorted)
    {
        if (!IsCommonName(name))
        {
            text = ReplaceAll(text, name, replacement, true);
        }
    }
    return text;
}

// The value after a key that names a secret: password=..., "token": "...",
// Authorization: Bearer ...
std::string HideKeyValues(const std::string& text)
{
    static const char* const kKeys[] = { "password",   "passwd",     "passphrase",  "pwd",        "psk",
                                         "secret",     "token",      "apikey",      "api_key",    "api-key",
                                         "access_key", "accesskey",  "private_key", "privatekey", "authorization",
                                         "auth",       "credential", "ssid",        "cookie" };
    const std::string low = LowerText(text);
    std::vector<std::pair<size_t, size_t>> spans;
    for (const char* key : kKeys)
    {
        const std::string k(key);
        for (size_t at = low.find(k); at != std::string::npos; at = low.find(k, at + 1))
        {
            if (at > 0 && IsLetter(text[at - 1]))
            {
                continue;
            }
            // An author is not an authorization (CMake's CMD_AUTHOR=WARN).
            if (k == "auth" && low.compare(at + k.size(), 2, "or") == 0)
            {
                continue;
            }
            size_t i = at + k.size();
            for (size_t n = 0; i < text.size() && n < 24 && (IsWordByte(text[i]) || text[i] == '-'); ++n)
            {
                ++i;
            }
            if (i < text.size() && (text[i] == '"' || text[i] == '\''))
            {
                ++i;
            }
            while (i < text.size() && text[i] == ' ')
            {
                ++i;
            }
            if (i >= text.size() || (text[i] != '=' && text[i] != ':'))
            {
                continue;
            }
            ++i;
            // A C++ scope ("Auth::Login") is not a key and its value.
            if (text[i - 1] == ':' && i < text.size() && text[i] == ':')
            {
                continue;
            }
            while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            {
                ++i;
            }
            char quote = 0;
            if (i < text.size() && (text[i] == '"' || text[i] == '\''))
            {
                quote = text[i];
                ++i;
            }
            size_t end = i;
            if (quote)
            {
                while (end < text.size() && text[end] != quote && text[end] != '\n')
                {
                    ++end;
                }
            }
            else
            {
                while (end < text.size() && !IsValueEnd(text[end]))
                {
                    ++end;
                }
            }
            if (end == i)
            {
                continue;
            }
            const std::string value = LowerText(text.substr(i, end - i));
            if (value == "true" || value == "false" || value == "null" || value == "none")
            {
                continue;
            }
            // "Bearer <token>": the token is the secret.
            if (!quote && (value == "bearer" || value == "basic" || value == "token"))
            {
                size_t j = end;
                while (j < text.size() && text[j] == ' ')
                {
                    ++j;
                }
                size_t k2 = j;
                while (k2 < text.size() && !IsValueEnd(text[k2]))
                {
                    ++k2;
                }
                if (k2 > j)
                {
                    end = k2;
                }
            }
            spans.push_back({ i, end });
        }
    }
    return ReplaceSpans(text, std::move(spans), "<hidden>");
}

// Quoted text on a line about WiFi: the network's name.
std::string HideWifiNames(const std::string& text)
{
    const std::string low = LowerText(text);
    std::vector<std::pair<size_t, size_t>> spans;
    size_t lineStart = 0;
    while (lineStart < text.size())
    {
        size_t lineEnd = text.find('\n', lineStart);
        if (lineEnd == std::string::npos)
        {
            lineEnd = text.size();
        }
        const std::string_view line(low.data() + lineStart, lineEnd - lineStart);
        if (line.find("[wifi]") != std::string_view::npos || line.find("ssid") != std::string_view::npos ||
            line.find("wi-fi network") != std::string_view::npos || line.find("wifi network") != std::string_view::npos)
        {
            for (size_t i = lineStart; i < lineEnd; ++i)
            {
                if (text[i] != '\'' && text[i] != '"')
                {
                    continue;
                }
                const size_t close = text.find(text[i], i + 1);
                if (close == std::string::npos || close >= lineEnd)
                {
                    break;
                }
                if (close > i + 1)
                {
                    spans.push_back({ i + 1, close });
                }
                i = close;
            }
        }
        lineStart = lineEnd + 1;
    }
    return ReplaceSpans(text, std::move(spans), "<hidden>");
}

bool IsPublicHost(const std::string& host)
{
    static const char* const kHosts[] = { "github.com",
                                          "api.github.com",
                                          "codeload.github.com",
                                          "raw.githubusercontent.com",
                                          "objects.githubusercontent.com",
                                          "gitlab.com",
                                          "dekiengine.com",
                                          "www.dekiengine.com",
                                          "dekiengine.github.io",
                                          "dl.espressif.com",
                                          "docs.espressif.com",
                                          "localhost",
                                          "127.0.0.1" };
    return std::any_of(std::begin(kHosts), std::end(kHosts), [&](const char* h) { return host == h; });
}

bool IsRepositoryHost(const std::string& host)
{
    return host == "github.com" || host == "gitlab.com" || host == "codeload.github.com" ||
           host == "raw.githubusercontent.com" || host == "api.github.com";
}

bool IsPublicOwner(const std::string& owner)
{
    static const char* const kOwners[] = { "dekiengine", "libsdl-org", "espressif", "nothings", "ocornut",
                                           "freetype",   "google",     "kitware",   "msys2",    "microsoft" };
    const std::string low = LowerText(owner);
    return std::any_of(std::begin(kOwners), std::end(kOwners), [&](const char* o) { return low == o; });
}

// "<path>" of a URL on `host`, with a private owner and repository hidden,
// or all of it on a host that is not public.
std::string ScrubUrlPath(const std::string& host, const std::string& path)
{
    if (path.empty())
    {
        return path;
    }
    if (!IsPublicHost(host))
    {
        return "/<hidden>";
    }
    if (!IsRepositoryHost(host))
    {
        return path;
    }
    std::vector<std::string> parts;
    std::stringstream in(path);
    std::string part;
    while (std::getline(in, part, '/'))
    {
        parts.push_back(part);
    }
    // parts[0] is the empty text before the first '/'.
    size_t owner = 1;
    if (host == "api.github.com" && parts.size() > 1 && parts[1] == "repos")
    {
        owner = 2;
    }
    if (parts.size() > owner && !parts[owner].empty() && !IsPublicOwner(parts[owner]))
    {
        parts[owner] = "<owner>";
        if (parts.size() > owner + 1)
        {
            parts[owner + 1] = "<repo>";
        }
    }
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        out += (i == 0 ? "" : "/") + parts[i];
    }
    if (path.back() == '/')
    {
        out += '/';
    }
    return out;
}

// scheme://user:password@host:port/path?query, with the user and password,
// the query, and a host or repository that is not public hidden.
std::string ScrubUrl(const std::string& url, size_t schemeEnd)
{
    std::string rest = url.substr(schemeEnd + 3);
    std::string out = url.substr(0, schemeEnd + 3);
    const size_t query = rest.find_first_of("?#");
    std::string tail;
    if (query != std::string::npos)
    {
        tail = rest[query] == '?' ? "?<hidden>" : "";
        rest.resize(query);
    }
    size_t slash = rest.find('/');
    std::string authority = rest.substr(0, slash);
    const std::string path = slash == std::string::npos ? "" : rest.substr(slash);
    const size_t at = authority.rfind('@');
    if (at != std::string::npos)
    {
        out += "<hidden>@";
        authority = authority.substr(at + 1);
    }
    std::string host = authority;
    std::string port;
    const size_t colon = host.rfind(':');
    if (colon != std::string::npos && host.find(']') == std::string::npos)
    {
        port = host.substr(colon);
        host.resize(colon);
    }
    host = LowerText(host);
    out += IsPublicHost(host) ? host : "<host>";
    out += port;
    out += ScrubUrlPath(host, path);
    return out + tail;
}

std::string HideUrls(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    size_t from = 0;
    for (size_t mark = text.find("://"); mark != std::string::npos; mark = text.find("://", mark + 3))
    {
        size_t start = mark;
        while (start > from && (IsLetter(text[start - 1]) || text[start - 1] == '+' || text[start - 1] == '-'))
        {
            --start;
        }
        if (start == mark || LowerText(text.substr(start, mark - start)) == "file")
        {
            continue;
        }
        size_t end = mark + 3;
        while (end < text.size() && !IsUrlEnd(text[end]))
        {
            ++end;
        }
        out.append(text, from, start - from);
        out += ScrubUrl(text.substr(start, end - start), mark - start);
        from = end;
        mark = end > 3 ? end - 3 : end;
    }
    out.append(text, from, std::string::npos);

    // git@host:owner/repo.git, the SSH form.
    std::string result;
    result.reserve(out.size());
    from = 0;
    for (size_t at = out.find("git@"); at != std::string::npos; at = out.find("git@", at + 4))
    {
        if (at > 0 && IsWordByte(out[at - 1]))
        {
            continue;
        }
        const size_t colon = out.find(':', at + 4);
        size_t end = at + 4;
        while (end < out.size() && !IsUrlEnd(out[end]))
        {
            ++end;
        }
        if (colon == std::string::npos || colon >= end)
        {
            continue;
        }
        const std::string host = LowerText(out.substr(at + 4, colon - at - 4));
        result.append(out, from, at - from);
        result += "git@" + (IsPublicHost(host) ? host : std::string("<host>")) + ":" +
                  ScrubUrlPath(host, "/" + out.substr(colon + 1, end - colon - 1)).substr(1);
        from = end;
    }
    result.append(out, from, std::string::npos);
    return result;
}

std::string HideEmails(const std::string& text)
{
    std::vector<std::pair<size_t, size_t>> spans;
    for (size_t at = text.find('@'); at != std::string::npos; at = text.find('@', at + 1))
    {
        auto isLocal = [](char c)
        { return IsLetter(c) || IsDigit(c) || c == '.' || c == '_' || c == '%' || c == '+' || c == '-'; };
        size_t begin = at;
        while (begin > 0 && isLocal(text[begin - 1]))
        {
            --begin;
        }
        size_t end = at + 1;
        while (end < text.size() && (IsLetter(text[end]) || IsDigit(text[end]) || text[end] == '.' || text[end] == '-'))
        {
            ++end;
        }
        while (end > at + 1 && text[end - 1] == '.')
        {
            --end;
        }
        const std::string local = text.substr(begin, at - begin);
        const std::string domain = text.substr(at + 1, end - at - 1);
        const size_t dot = domain.rfind('.');
        if (local.empty() || local == "git" || dot == std::string::npos || domain.size() - dot < 3)
        {
            continue;
        }
        const std::string top = domain.substr(dot + 1);
        if (!std::all_of(top.begin(), top.end(), IsLetter))
        {
            continue;
        }
        spans.push_back({ begin, end });
    }
    return ReplaceSpans(text, std::move(spans), "<email>");
}

// Access tokens by the shape their services give them.
std::string HideTokens(const std::string& text)
{
    static const char* const kPrefixes[] = { "ghp_", "gho_",  "ghu_",  "ghs_",  "ghr_", "github_pat_", "glpat-",
                                             "sk-",  "xoxb-", "xoxp-", "xoxa-", "AKIA", "AIza",        "eyJ" };
    std::vector<std::pair<size_t, size_t>> spans;
    for (const char* prefix : kPrefixes)
    {
        const std::string p(prefix);
        for (size_t at = text.find(p); at != std::string::npos; at = text.find(p, at + 1))
        {
            if (at > 0 && IsWordByte(text[at - 1]))
            {
                continue;
            }
            size_t end = at + p.size();
            while (end < text.size() && (IsLetter(text[end]) || IsDigit(text[end]) || text[end] == '_' ||
                                         text[end] == '-' || text[end] == '.'))
            {
                ++end;
            }
            if (end - at - p.size() >= 16)
            {
                spans.push_back({ at, end });
            }
        }
    }
    return ReplaceSpans(text, std::move(spans), "<token>");
}

// IPv4 addresses but loopback, and what reads as a version (x.y.0.0).
std::string HideAddresses(const std::string& text)
{
    std::vector<std::pair<size_t, size_t>> spans;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (!IsDigit(text[i]) || (i > 0 && (IsWordByte(text[i - 1]) || text[i - 1] == '.')))
        {
            continue;
        }
        int parts[4] = {};
        size_t j = i;
        int n = 0;
        for (; n < 4; ++n)
        {
            size_t digits = 0;
            int value = 0;
            while (j < text.size() && IsDigit(text[j]) && digits < 4)
            {
                value = value * 10 + (text[j] - '0');
                ++j;
                ++digits;
            }
            if (digits == 0 || digits > 3 || value > 255)
            {
                break;
            }
            parts[n] = value;
            if (n < 3)
            {
                if (j >= text.size() || text[j] != '.')
                {
                    break;
                }
                ++j;
            }
        }
        if (n < 4)
        {
            continue;
        }
        const bool continues =
            j < text.size() && (IsWordByte(text[j]) || (text[j] == '.' && j + 1 < text.size() && IsDigit(text[j + 1])));
        const bool loopback = parts[0] == 127 || (parts[0] == 0 && parts[1] == 0 && parts[2] == 0 && parts[3] == 0);
        const bool version = parts[2] == 0 && parts[3] == 0;
        if (!continues && !loopback && !version)
        {
            spans.push_back({ i, j });
        }
        i = j;
    }
    std::string out = ReplaceSpans(text, std::move(spans), "<ip>");

    // MAC addresses: six hex pairs between ':' or '-'.
    spans.clear();
    for (size_t i = 0; i + 17 <= out.size(); ++i)
    {
        if (i > 0 && (IsWordByte(out[i - 1]) || out[i - 1] == ':' || out[i - 1] == '-'))
        {
            continue;
        }
        const char sep = out[i + 2];
        if (sep != ':' && sep != '-')
        {
            continue;
        }
        bool mac = true;
        for (size_t k = 0; k < 17 && mac; ++k)
        {
            mac = (k % 3 == 2) ? out[i + k] == sep : IsHex(out[i + k]);
        }
        if (mac && (i + 17 == out.size() || !(IsWordByte(out[i + 17]) || out[i + 17] == sep)))
        {
            spans.push_back({ i, i + 17 });
            i += 16;
        }
    }
    return ReplaceSpans(out, std::move(spans), "<mac>");
}

// The "name" deki.json gives the project.
std::string ProjectNameIn(const fs::path& dekiJson)
{
    std::string text;
    if (!ReadFileCapped(dekiJson, text))
    {
        return {};
    }
    const size_t key = text.find("\"name\"");
    if (key == std::string::npos)
    {
        return {};
    }
    const size_t open = text.find('"', text.find(':', key + 6));
    const size_t close = open == std::string::npos ? open : text.find('"', open + 1);
    return close == std::string::npos ? std::string() : text.substr(open + 1, close - open - 1);
}

// The text of each `"key": "value"` in a JSON file, \\ and \" read back.
std::vector<std::string> JsonStrings(const std::string& text, const std::string& key)
{
    std::vector<std::string> values;
    const std::string quoted = "\"" + key + "\"";
    for (size_t at = text.find(quoted); at != std::string::npos; at = text.find(quoted, at + 1))
    {
        size_t i = at + quoted.size();
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
        {
            ++i;
        }
        if (i >= text.size() || text[i] != ':')
        {
            continue;
        }
        ++i;
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
        {
            ++i;
        }
        if (i >= text.size() || text[i] != '"')
        {
            continue;
        }
        std::string value;
        for (++i; i < text.size() && text[i] != '"'; ++i)
        {
            if (text[i] == '\\' && i + 1 < text.size())
            {
                ++i;
            }
            value += text[i];
        }
        values.push_back(value);
    }
    return values;
}

// The name and email in the user's git configuration, which logs and URLs
// can carry.
void GitIdentity(const std::string& home, std::vector<std::string>& names)
{
    if (home.empty())
    {
        return;
    }
    std::ifstream in(Utf8Path(home) / ".gitconfig");
    std::string line;
    while (std::getline(in, line))
    {
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
        {
            continue;
        }
        std::string key = line.substr(0, eq);
        key.erase(std::remove_if(key.begin(), key.end(), [](char c) { return c == ' ' || c == '\t'; }), key.end());
        if (key != "name" && key != "email")
        {
            continue;
        }
        std::string value = line.substr(eq + 1);
        while (!value.empty() && (value.front() == ' ' || value.front() == '\t' || value.front() == '"'))
        {
            value.erase(0, 1);
        }
        while (!value.empty() && (value.back() == ' ' || value.back() == '\r' || value.back() == '"'))
        {
            value.pop_back();
        }
        if (!value.empty())
        {
            names.push_back(value);
        }
    }
}

std::string Timestamp(const char* format)
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buf[64];
    std::strftime(buf, sizeof(buf), format, &local);
    return buf;
}

}  // namespace

ScrubNames ScrubNamesFor(const std::string& projectPath)
{
    ScrubNames names;
#ifdef _WIN32
    names.home = EnvText("USERPROFILE");
    names.users.push_back(EnvText("USERNAME"));
    names.computers.push_back(EnvText("COMPUTERNAME"));
    names.computers.push_back(EnvText("USERDOMAIN"));
    names.computers.push_back(EnvText("USERDNSDOMAIN"));
#else
    names.home = EnvText("HOME");
    names.users.push_back(EnvText("USER"));
    names.users.push_back(EnvText("LOGNAME"));
    names.computers.push_back(EnvText("HOSTNAME"));
    char host[256] = {};
    if (gethostname(host, sizeof(host) - 1) == 0)
    {
        names.computers.push_back(host);
    }
#endif
    if (!names.home.empty())
    {
        names.users.push_back(PathText(Utf8Path(names.home).filename()));
    }
    GitIdentity(names.home, names.users);
    if (!projectPath.empty())
    {
        std::error_code ec;
        const fs::path root = fs::absolute(Utf8Path(projectPath), ec).lexically_normal();
        names.project = PathText(root);
        names.projectNames.push_back(PathText(root.filename()));
        names.projectNames.push_back(ProjectNameIn(root / "deki.json"));
    }

    // The editor's list of projects: logs name the ones opened before.
    std::string list;
    if (ReadFileCapped(Utf8Path(EditorSettings::GetSettingsDir()) / "projects.json", list))
    {
        auto same = [](std::string a, std::string b)
        {
            std::replace(a.begin(), a.end(), '\\', '/');
            std::replace(b.begin(), b.end(), '\\', '/');
            return LowerText(a) == LowerText(b);
        };
        for (const std::string& path : JsonStrings(list, "path"))
        {
            if (!same(path, names.project))
            {
                names.otherProjects.push_back(path);
                names.otherProjectNames.push_back(PathText(Utf8Path(path).filename()));
            }
        }
        for (const std::string& name : JsonStrings(list, "name"))
        {
            const bool ours = std::any_of(names.projectNames.begin(), names.projectNames.end(),
                                          [&](const std::string& n) { return LowerText(n) == LowerText(name); });
            if (!ours)
            {
                names.otherProjectNames.push_back(name);
            }
        }
    }
    names.editors.push_back(EditorPaths::GetExecutableDir());
    // The editor the project was last built with, which can be another copy:
    // its toolchain's compiler, and the ninja beside its executable.
    std::string cache;
    if (!names.project.empty() &&
        ReadFileCapped(Utf8Path(names.project) / "generated" / "build" / "CMakeCache.txt", cache))
    {
        std::stringstream lines(cache);
        std::string line;
        while (std::getline(lines, line))
        {
            const size_t eq = line.find('=');
            if (eq == std::string::npos ||
                (!line.starts_with("CMAKE_CXX_COMPILER:") && !line.starts_with("CMAKE_MAKE_PROGRAM:")))
            {
                continue;
            }
            std::string value = line.substr(eq + 1);
            std::replace(value.begin(), value.end(), '\\', '/');
            const size_t toolchain = value.find("/toolchain/");
            if (toolchain != std::string::npos)
            {
                names.editors.push_back(value.substr(0, toolchain));
            }
            else if (line.starts_with("CMAKE_MAKE_PROGRAM:"))
            {
                const fs::path folder = Utf8Path(value).parent_path();
                std::error_code ec;
                if (fs::exists(folder / "toolchain", ec))
                {
                    names.editors.push_back(PathText(folder));
                }
            }
        }
    }

    auto prune = [](std::vector<std::string>& list)
    { list.erase(std::remove(list.begin(), list.end(), std::string()), list.end()); };
    prune(names.users);
    prune(names.computers);
    prune(names.projectNames);
    prune(names.otherProjects);
    prune(names.otherProjectNames);
    prune(names.editors);
    return names;
}

std::string ScrubReportText(const std::string& text, const ScrubNames& names)
{
    // The most particular first: the project folder can be in the home
    // folder, and both hold the user's name.
    std::string out = HidePath(text, names.project, "<project>");
    auto longestFirst = [](std::vector<std::string> paths)
    {
        std::sort(paths.begin(), paths.end(),
                  [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
        return paths;
    };
    for (const std::string& other : longestFirst(names.otherProjects))
    {
        out = HidePath(out, other, "<other project>");
    }
    for (const std::string& editor : longestFirst(names.editors))
    {
        out = HidePath(out, editor, "<editor>");
    }
#ifdef _WIN32
    out = HidePath(out, names.home, "%USERPROFILE%");
#else
    out = HidePath(out, names.home, "~");
#endif
    out = HideUrls(out);
    out = HideKeyValues(out);
    out = HideWifiNames(out);
    out = HideEmails(out);
    out = HideTokens(out);
    out = HideAddresses(out);
    out = HideNames(out, names.projectNames, "<project name>");
    out = HideNames(out, names.otherProjectNames, "<other project>");
    out = HideNames(out, names.users, "<user>");
    out = HideNames(out, names.computers, "<computer>");
    return out;
}

bool WriteStoredZip(const std::string& path, const std::vector<ZipEntry>& entries, std::string& error)
{
    if (entries.size() >= 0xFFFF)
    {
        error = "too many files for a zip";
        return false;
    }
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    const uint32_t dosTime = (local.tm_hour << 11) | (local.tm_min << 5) | (local.tm_sec / 2);
    const uint32_t dosDate = ((std::max(local.tm_year, 80) - 80) << 9) | ((local.tm_mon + 1) << 5) | local.tm_mday;
    // General purpose flag bit 11: names are UTF-8.
    const uint32_t utf8Flag = 0x0800;

    std::ofstream file(Utf8Path(path), std::ios::binary | std::ios::trunc);
    if (!file)
    {
        error = "cannot write " + path;
        return false;
    }
    std::string central;
    uint64_t offset = 0;
    for (const ZipEntry& entry : entries)
    {
        if (entry.data.size() >= 0xFFFFFFFFull || offset >= 0xFFFFFFFFull)
        {
            error = "the report would pass 4 GB";
            return false;
        }
        const uint32_t crc = ZipCrc32(entry.data);
        const uint32_t size = static_cast<uint32_t>(entry.data.size());
        std::string local;
        Put32(local, 0x04034b50);
        Put16(local, 20);
        Put16(local, utf8Flag);
        Put16(local, 0);
        Put16(local, dosTime);
        Put16(local, dosDate);
        Put32(local, crc);
        Put32(local, size);
        Put32(local, size);
        Put16(local, static_cast<uint32_t>(entry.name.size()));
        Put16(local, 0);
        local += entry.name;

        Put32(central, 0x02014b50);
        Put16(central, 20);
        Put16(central, 20);
        Put16(central, utf8Flag);
        Put16(central, 0);
        Put16(central, dosTime);
        Put16(central, dosDate);
        Put32(central, crc);
        Put32(central, size);
        Put32(central, size);
        Put16(central, static_cast<uint32_t>(entry.name.size()));
        Put16(central, 0);
        Put16(central, 0);
        Put16(central, 0);
        Put16(central, 0);
        Put32(central, 0);
        Put32(central, static_cast<uint32_t>(offset));
        central += entry.name;

        file.write(local.data(), static_cast<std::streamsize>(local.size()));
        file.write(entry.data.data(), static_cast<std::streamsize>(entry.data.size()));
        offset += local.size() + entry.data.size();
    }
    if (offset + central.size() >= 0xFFFFFFFFull)
    {
        error = "the report would pass 4 GB";
        return false;
    }
    std::string end;
    Put32(end, 0x06054b50);
    Put16(end, 0);
    Put16(end, 0);
    Put16(end, static_cast<uint32_t>(entries.size()));
    Put16(end, static_cast<uint32_t>(entries.size()));
    Put32(end, static_cast<uint32_t>(central.size()));
    Put32(end, static_cast<uint32_t>(offset));
    Put16(end, 0);
    file.write(central.data(), static_cast<std::streamsize>(central.size()));
    file.write(end.data(), static_cast<std::streamsize>(end.size()));
    file.close();
    if (!file)
    {
        error = "cannot write " + path;
        return false;
    }
    return true;
}

std::string DescribeSystem(const std::string& projectPath)
{
    std::ostringstream out;
    out << "Deki problem report, " << Timestamp("%Y-%m-%d %H:%M:%S") << "\n";
    out << EditorVersionLine() << "\n";
    out << "Compiler: " << DEKI_EDITOR_CXX_COMPILER << "\n";
    DescribeMachine(out);
    DescribeTools(out);
    DescribeProject(out, projectPath);
    return out.str();
}

namespace
{

std::vector<ZipEntry> CollectUnscrubbed(const std::string& projectPath)
{
    std::vector<ZipEntry> entries;
    entries.push_back({ "system.txt", DescribeSystem(projectPath) });

    // The editor's logs. A command-line run has not opened the log, so the
    // folder is the one the editor writes it to.
    EditorLogFile::Flush();
    std::string logPath = EditorLogFile::GetLogPath();
    std::string previousPath = EditorLogFile::GetPreviousLogPath();
    if (logPath.empty())
    {
        const fs::path dir = Utf8Path(EditorSettings::GetSettingsDir());
        logPath = PathText(dir / "Editor.log");
        previousPath = PathText(dir / "Editor-prev.log");
    }
    AddFile(entries, Utf8Path(logPath), "Editor.log");
    AddFile(entries, Utf8Path(previousPath), "Editor-prev.log");

    // The crash logs, not the dumps: a dump holds the editor's memory.
    std::error_code ec;
    const fs::path crashDir = Utf8Path(EditorPaths::GetExecutableDir()) / "crash";
    std::vector<fs::directory_entry> crashes;
    for (const fs::directory_entry& e : fs::directory_iterator(crashDir, ec))
    {
        if (e.is_regular_file(ec) && e.path().extension() != ".dmp")
        {
            crashes.push_back(e);
        }
    }
    std::sort(crashes.begin(), crashes.end(),
              [](const fs::directory_entry& a, const fs::directory_entry& b)
              {
                  std::error_code e1;
                  std::error_code e2;
                  return a.last_write_time(e1) > b.last_write_time(e2);
              });
    for (size_t i = 0; i < crashes.size() && i < 5; ++i)
    {
        AddFile(entries, crashes[i].path(), "crash/" + PathText(crashes[i].path().filename()));
    }

    if (projectPath.empty())
    {
        return entries;
    }
    // The project's description and package lists, and each package's
    // manifest, but not its assets, code or settings/ (settings can hold a
    // WiFi password).
    const fs::path root = Utf8Path(projectPath);
    for (const char* name : { "deki.json", "deki-packages.json", "deki-packages-lock.json" })
    {
        AddFile(entries, root / name, std::string("project/") + name);
    }
    AddFile(entries, root / "settings" / "editor_version.txt", "project/settings/editor_version.txt");
    for (const fs::directory_entry& e : fs::directory_iterator(root / "packages", ec))
    {
        const std::string name = PathText(e.path().filename());
        AddFile(entries, e.path() / "package.json", "project/packages/" + name + "/package.json");
    }
    const fs::path build = root / "generated" / "build";
    AddFile(entries, build / "CMakeCache.txt", "project/generated/build/CMakeCache.txt");
    AddFile(entries, build / "CMakeFiles" / "CMakeConfigureLog.yaml",
            "project/generated/build/CMakeFiles/CMakeConfigureLog.yaml");
    AddFile(entries, build / "CMakeFiles" / "CMakeError.log", "project/generated/build/CMakeFiles/CMakeError.log");
    AddFile(entries, root / "generated" / "editor.lock", "project/generated/editor.lock");
    return entries;
}

}  // namespace

std::vector<ZipEntry> CollectProblemReport(const std::string& projectPath)
{
    std::vector<ZipEntry> entries = CollectUnscrubbed(projectPath);
    const ScrubNames names = ScrubNamesFor(projectPath);
    for (ZipEntry& entry : entries)
    {
        entry.name = ScrubReportText(entry.name, names);
        entry.data = ScrubReportText(entry.data, names);
    }
    return entries;
}

std::string ProblemReportFolder()
{
#ifdef _WIN32
    wchar_t desktop[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop)))
    {
        return PathText(fs::path(std::wstring(desktop)));
    }
    const std::string home = EnvText("USERPROFILE");
#else
    const std::string home = EnvText("HOME");
    std::error_code ec;
    if (!home.empty() && fs::is_directory(Utf8Path(home) / "Desktop", ec))
    {
        return PathText(Utf8Path(home) / "Desktop");
    }
#endif
    return home.empty() ? PathText(fs::current_path()) : home;
}

bool SaveProblemReport(const std::string& projectPath, const std::string& folder, std::string& zipPath,
                       std::string& error)
{
    const std::vector<ZipEntry> entries = CollectProblemReport(projectPath);
    zipPath = PathText(Utf8Path(folder) / ("deki-problem-report-" + Timestamp("%Y%m%d-%H%M%S") + ".zip"));
    return WriteStoredZip(zipPath, entries, error);
}

}  // namespace DekiEditor
