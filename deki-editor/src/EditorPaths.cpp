// EditorPaths: the editor's shared path utilities (data directory,
// executable directory, home).

#include <deki-editor/EditorPaths.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <cstdlib>
#include <unistd.h>  // readlink - for resolving /proc/self/exe
#endif

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <climits>
#include <cstdlib>
#endif

#ifdef _WIN32
namespace
{

// Whether a program without a UTF-8 manifest, as most compilers are, reads
// every letter of `utf8Path`: Windows hands it paths in the system's code
// page, so a Greek user name on a Western Windows reaches it as question
// marks. The editor's own GetACP is UTF-8 by its manifest, so the system's
// is read from the registry.
bool SystemCodePageReads(const std::string& utf8Path)
{
    unsigned int codePage = 0;
    wchar_t value[16] = {};
    DWORD size = sizeof(value) - sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", L"ACP", RRF_RT_REG_SZ,
                     nullptr, value, &size) == ERROR_SUCCESS)
    {
        codePage = static_cast<unsigned int>(wcstoul(value, nullptr, 10));
    }
    if (codePage == 0)
    {
        codePage = GetACP();
    }
    if (codePage == CP_UTF8 || utf8Path.empty())
    {
        return true;
    }
    const int bytes = static_cast<int>(utf8Path.size());
    const int wideLength = MultiByteToWideChar(CP_UTF8, 0, utf8Path.data(), bytes, nullptr, 0);
    if (wideLength <= 0)
    {
        return true;
    }
    std::wstring wide(static_cast<size_t>(wideLength), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8Path.data(), bytes, wide.data(), wideLength);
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
}

// A folder for the board tools with letters they read, for a user whose own
// folder has others: ProgramData, which every user may make folders in, then
// one folder per user, named by a number made from the user's folder (it says
// nothing of the name). Empty when it cannot be made or read either.
std::string PlainToolchainsDir(const std::string& home)
{
    const char* programData = getenv("ProgramData");
    std::string root = programData && programData[0] != '\0' ? programData : "C:/ProgramData";
    std::replace(root.begin(), root.end(), '\\', '/');

    // FNV-1a, 64 bits.
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char c : home)
    {
        hash ^= c;
        hash *= 1099511628211ull;
    }
    char number[17] = {};
    snprintf(number, sizeof(number), "%016llx", static_cast<unsigned long long>(hash));

    const std::string dir = root + "/deki-editor/users/" + number + "/toolchains";
    if (!SystemCodePageReads(dir))
    {
        return "";
    }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(std::u8string(dir.begin(), dir.end())), ec);
    if (ec)
    {
        return "";
    }
    return dir;
}

}  // namespace
#endif

namespace DekiEditor
{

std::string EditorPaths::GetUserHomeDir()
{
#ifdef _WIN32
    // USERPROFILE first: the most reliable on Windows.
    const char* userProfile = getenv("USERPROFILE");
    if (userProfile && userProfile[0] != '\0')
    {
        std::string result(userProfile);
        std::replace(result.begin(), result.end(), '\\', '/');
        return result;
    }

    // Fallback: SHGetFolderPath
    char path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PROFILE, nullptr, 0, path)))
    {
        std::string result(path);
        std::replace(result.begin(), result.end(), '\\', '/');
        return result;
    }
    return "";
#else
    const char* home = getenv("HOME");
    return home ? std::string(home) : "";
#endif
}

std::string EditorPaths::GetEditorDataDir()
{
    std::string home = GetUserHomeDir();
    if (home.empty())
    {
        return "";
    }

#ifdef _WIN32
    return home + "/.deki-editor";
#else
    // XDG on Linux and macOS: $XDG_DATA_HOME when set, as the spec says, else
    // ~/.local/share.
    //
    // An existing ~/.deki-editor is kept, so installed toolchains and board
    // packs stay where they are; only a fresh install uses the XDG location.
    const std::string legacy = home + "/.deki-editor";
    std::error_code ec;
    if (std::filesystem::exists(legacy, ec))
    {
        return legacy;
    }

    const char* xdg = getenv("XDG_DATA_HOME");
    if (xdg && xdg[0] != '\0')
    {
        return std::string(xdg) + "/deki-editor";
    }
    return home + "/.local/share/deki-editor";
#endif
}

std::string EditorPaths::GetToolchainsDir()
{
    std::string dataDir = GetEditorDataDir();
    if (dataDir.empty())
    {
        return "";
    }
    const std::string inHome = dataDir + "/toolchains";
#ifdef _WIN32
    // The board tools Deki installs (ESP-IDF's compilers and others) read
    // paths in the system's code page only, and they are not Deki's to
    // change. Under a user folder named in letters outside it, they go to a
    // folder they can read instead. Worked out once per user folder.
    static std::mutex lock;
    static std::string lastHome;
    static std::string lastDir;
    const std::lock_guard<std::mutex> guard(lock);
    if (inHome != lastHome)
    {
        lastHome = inHome;
        lastDir = inHome;
        if (!SystemCodePageReads(inHome))
        {
            const std::string plain = PlainToolchainsDir(GetUserHomeDir());
            if (!plain.empty())
            {
                lastDir = plain;
            }
        }
    }
    return lastDir;
#else
    return inHome;
#endif
}

std::string EditorPaths::GetBoardPacksDir()
{
    std::string dataDir = GetEditorDataDir();
    if (dataDir.empty())
    {
        return "";
    }
    return dataDir + "/board-packs";
}

std::string EditorPaths::GetBuildersDir()
{
    std::string dataDir = GetEditorDataDir();
    if (dataDir.empty())
    {
        return "";
    }
    return dataDir + "/builders";
}

std::string EditorPaths::GetExecutableDir()
{
#ifdef _WIN32
    char buf[MAX_PATH];
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string result = std::filesystem::path(buf).parent_path().string();
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
#elif defined(__APPLE__)
    // macOS has no /proc: ask dyld for the executable path.
    char buf[PATH_MAX];
    uint32_t size = sizeof(buf);
    if (_NSGetExecutablePath(buf, &size) == 0)
    {
        char resolved[PATH_MAX];
        const char* p = realpath(buf, resolved) ? resolved : buf;
        return std::filesystem::path(p).parent_path().string();
    }
    return "";
#else
    // Linux: /proc/self/exe
    char buf[4096];
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0)
    {
        buf[len] = '\0';
        return std::filesystem::path(buf).parent_path().string();
    }
    return "";
#endif
}

}  // namespace DekiEditor
