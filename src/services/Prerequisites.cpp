#include "Prerequisites.h"
#include <deki-editor/BundledToolchain.h>
#include "PluginToolchain.h"

#include <deki-editor/Localization.h>
#include <deki-editor/ShellCommand.h>

#include <array>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace DekiEditor
{

namespace
{

/// Runs a command and returns its first line of output, or "" if it could not run.
///
/// Goes through RunShellCommand, which starts the shell without a window;
/// _popen would flash a console up in a windowed program for every probe.
///
/// An answer is kept for the rest of the session: these are version probes
/// of installed tools, and every project open would ask again. A failed probe
/// is not kept, so a tool installed while the editor runs is seen next time.
std::string RunCapture(const std::string& cmd)
{
    static std::mutex s_Mutex;
    static std::unordered_map<std::string, std::string> s_Answers;
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        const auto it = s_Answers.find(cmd);
        if (it != s_Answers.end())
        {
            return it->second;
        }
    }

#ifdef _WIN32
    const std::string line = cmd + " 2>NUL";
#else
    const std::string line = cmd + " 2>/dev/null";
#endif
    std::string out;
    bool first = true;
    const int rc = RunShellCommand(line, "",
                                   [&](const std::string& l)
                                   {
                                       if (first)
                                       {
                                           out = l;
                                       }
                                       first = false;
                                   });
    if (rc != 0)
    {
        return "";
    }

    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '\r'))
    {
        out.pop_back();
    }
    if (!out.empty())
    {
        std::lock_guard<std::mutex> lock(s_Mutex);
        s_Answers[cmd] = out;
    }
    return out;
}

/// Whether `tool` can be run: a path that exists, or a name found on PATH.
/// Looked up here, not by running `where` or `command -v`, which cost a
/// process each.
bool ToolExists(const std::string& tool)
{
    namespace fs = std::filesystem;
    std::error_code ec;
#ifdef _WIN32
    std::vector<std::string> exts = { "" };
    {
        const char* pathext = std::getenv("PATHEXT");
        std::string list = pathext ? pathext : ".COM;.EXE;.BAT;.CMD";
        size_t start = 0;
        while (start <= list.size())
        {
            const size_t end = list.find(';', start);
            const std::string e = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!e.empty())
            {
                exts.push_back(e);
            }
            if (end == std::string::npos)
            {
                break;
            }
            start = end + 1;
        }
    }
    const char sep = ';';
#else
    const std::vector<std::string> exts = { "" };
    const char sep = ':';
#endif
    auto runnable = [&](const fs::path& p)
    {
        for (const std::string& e : exts)
        {
            fs::path candidate = p;
            candidate += e;
            if (fs::is_regular_file(candidate, ec))
            {
                return true;
            }
        }
        return false;
    };

    if (tool.find('/') != std::string::npos || tool.find('\\') != std::string::npos)
    {
        return runnable(fs::path(tool));
    }

    const char* path = std::getenv("PATH");
    if (!path)
    {
        return false;
    }
    const std::string dirs = path;
    size_t start = 0;
    while (start <= dirs.size())
    {
        const size_t end = dirs.find(sep, start);
        std::string dir = dirs.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"')
        {
            dir = dir.substr(1, dir.size() - 2);
        }
        if (!dir.empty() && runnable(fs::path(dir) / tool))
        {
            return true;
        }
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return false;
}

/// Leading integer of a version string ("16.0.1" -> 16). -1 if unparseable.
int MajorVersion(const std::string& v)
{
    size_t i = 0;
    while (i < v.size() && !isdigit(static_cast<unsigned char>(v[i])))
    {
        ++i;
    }
    if (i >= v.size())
    {
        return -1;
    }
    return std::atoi(v.c_str() + i);
}

/// Finds a g++ new enough for the C++26 reflection codegen. Follows the
/// find_program order of the generated CMakeLists, so the report and the
/// build pick the same compiler.
Prerequisite CheckReflectionCompiler()
{
    Prerequisite p;
    p.name = "Deki's compiler (GCC 16)";
    p.why = TrMark("builds your games, the packages and the editor plugin; it comes with Deki");
#ifdef _WIN32
    p.install = "Install MSYS2 and `pacman -S mingw-w64-x86_64-gcc`, or set DEKI_GXX16 "
                "to a g++ 16+ binary";
#elif defined(__APPLE__)
    p.install = "brew install gcc@16  (Apple clang cannot do C++26 static reflection)";
#else
    p.install = "sudo add-apt-repository ppa:ubuntu-toolchain-r/test && "
                "sudo apt install g++-16   (no current distro ships GCC 16 by default)";
#endif

    // The compiler project builds use: the bundled one in a packaged install,
    // otherwise the one the editor was built with (packages are dlopen'd into
    // this process, so it has to match). Probing anything else would report a
    // tool the build never runs.
    const std::string projectCxx = ProjectCxxCompiler();
    for (const std::string& candidate : { projectCxx, std::string("g++-16"), std::string("g++") })
    {
        if (!ToolExists(candidate))
        {
            continue;
        }
        const std::string version = RunCapture(candidate + " -dumpversion");
        if (MajorVersion(version) >= 16)
        {
            p.found = candidate + " " + version;
            p.ok = true;
            return p;
        }
    }
    return p;
}

/// The compiler PluginToolchain picks for the editor's ABI, the one package
/// and plugin builds run.
[[maybe_unused]] Prerequisite CheckPluginToolchain()
{
    const PluginToolchainInfo& tc = PluginToolchain::Get();
    Prerequisite p;
    p.name = "C++ compiler for packages and the plugin";
    p.why = "compiles project packages and the plugin with the editor's ABI";
    p.install = PluginToolchain::InstallHint();
    p.required = true;
    p.ok = tc.valid;
    if (tc.valid)
    {
        p.found = tc.displayName + " (" + tc.cxxCompiler + ")";
    }
    return p;
}

Prerequisite CheckTool(const std::string& tool, const std::string& why, const std::string& install, bool required,
                       const std::string& versionArg = "--version")
{
    Prerequisite p;
    p.name = tool;
    p.why = why;
    p.install = install;
    p.required = required;
    if (ToolExists(tool))
    {
        p.found = RunCapture(tool + " " + versionArg);
        if (p.found.empty())
        {
            p.found = "present";
        }
        p.ok = true;
    }
    return p;
}

}  // namespace

std::vector<Prerequisite> CheckPrerequisites()
{
    std::vector<Prerequisite> results;

    PickUpNewlyInstalledTools();

#ifdef _WIN32
    const char* cmakeInstall = "winget install Kitware.CMake";
    const char* gitInstall = "winget install --id Git.Git -e --source winget";
    const char* gitRun = gitInstall;
#elif defined(__APPLE__)
    const char* cmakeInstall = "brew install cmake";
    const char* gitInstall = "xcode-select --install";
    const char* gitRun = gitInstall;
#else
    const char* cmakeInstall = "sudo apt install cmake";
    const char* gitInstall = "sudo apt install git   (Fedora: sudo dnf install git; Arch: sudo pacman -S git)";
    const char* gitRun = "";
#endif

    results.push_back(CheckReflectionCompiler());
    {
        Prerequisite cmake =
            CheckTool(ResolveTool("cmake"), TrMark("runs every project build; it comes with Deki"), cmakeInstall, true);
        cmake.name = "CMake";
        results.push_back(cmake);
    }
    {
        Prerequisite git =
            CheckTool("git", TrMark("downloads Deki's packages and keeps them up to date"), gitInstall, true);
        git.name = "Git";
        git.runInstall = gitRun;
        git.page = "https://git-scm.com/downloads";
        // Present means it answers: macOS has a git placeholder in /usr/bin
        // that only offers to install the Command Line Tools.
        if (git.ok && RunCapture("git --version").rfind("git version", 0) != 0)
        {
            git.ok = false;
            git.found.clear();
        }
#ifdef __APPLE__
        // One installer brings both: git, and the SDK and linker Deki's
        // compiler builds with.
        git.name = "Apple's Command Line Tools";
        git.why = TrMark("Apple's compiler tools, which Deki's compiler builds with; they include Git");
        git.page = "https://developer.apple.com/download/all/?q=command%20line%20tools";
        if (git.ok && RunCapture("xcode-select -p").empty())
        {
            git.ok = false;
            git.found.clear();
        }
#endif
        results.push_back(git);
    }

#ifdef _WIN32
    // ninja and sccache ship next to the executable on Windows. The compiler
    // that builds packages and the plugin must match the editor's own ABI: an
    // MSVC-built editor needs clang-cl or cl, a MinGW-built one uses the GCC
    // checked above. Must not demand clang-cl for both: that refuses machines
    // that build fine and skips the first build.
    if constexpr (PluginToolchain::HostAbi() == PluginAbi::Msvc)
    {
        results.push_back(CheckPluginToolchain());
    }
#else
    results.push_back(CheckTool(ResolveTool("ninja"), "the build generator the editor drives",
#if defined(__APPLE__)
                                "brew install ninja", true));
#else
                                "sudo apt install ninja-build", true));
#endif
    // No separate host compiler entry: project builds use the editor's own
    // compiler (checked above), so a system c++ would be a tool the build
    // never runs.
    // Without curl the registry is unreachable, so a new project gets none
    // of its packages: required on Linux, where a desktop may not have it.
    // macOS always has it.
#if defined(__APPLE__)
    results.push_back(CheckTool("curl", "fetches the Deki package registry", "brew install curl", false));
#else
    {
        Prerequisite curl =
            CheckTool("curl", TrMark("fetches the list of Deki's packages"),
                      "sudo apt install curl   (Fedora: sudo dnf install curl; Arch: sudo pacman -S curl)", true);
        curl.name = "curl";
        results.push_back(curl);
    }
#endif
#endif

    // A developer's switch to see the Setup screen on a computer that has
    // everything: DEKI_PRETEND_MISSING=git (names, comma-separated, any case).
    if (const char* pretend = std::getenv("DEKI_PRETEND_MISSING"); pretend && *pretend)
    {
        std::string names = std::string(",") + pretend + ",";
        std::transform(names.begin(), names.end(), names.begin(),
                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        for (Prerequisite& p : results)
        {
            std::string name = p.name;
            std::transform(name.begin(), name.end(), name.begin(),
                           [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            if (names.find("," + name + ",") != std::string::npos)
            {
                p.ok = false;
                p.found.clear();
            }
        }
    }

    return results;
}

std::string MergeSearchPath(const std::string& current, const std::string& more, char sep)
{
    const auto split = [sep](const std::string& list)
    {
        std::vector<std::string> out;
        size_t start = 0;
        while (start <= list.size())
        {
            const size_t end = list.find(sep, start);
            const std::string entry = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!entry.empty())
            {
                out.push_back(entry);
            }
            if (end == std::string::npos)
            {
                break;
            }
            start = end + 1;
        }
        return out;
    };
    const auto key = [](std::string entry)
    {
#ifdef _WIN32
        while (!entry.empty() && (entry.back() == '\\' || entry.back() == '/'))
        {
            entry.pop_back();
        }
        std::transform(entry.begin(), entry.end(), entry.begin(),
                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
#endif
        return entry;
    };

    std::vector<std::string> have;
    for (const std::string& entry : split(current))
    {
        have.push_back(key(entry));
    }
    std::string merged = current;
    for (const std::string& entry : split(more))
    {
        if (std::find(have.begin(), have.end(), key(entry)) != have.end())
        {
            continue;
        }
        have.push_back(key(entry));
        if (!merged.empty() && merged.back() != sep)
        {
            merged += sep;
        }
        merged += entry;
    }
    return merged;
}

#ifdef _WIN32
namespace
{

// A PATH value from the registry, with its %VARIABLES% expanded.
std::wstring RegistryPath(HKEY root, const wchar_t* key)
{
    DWORD size = 0;
    if (RegGetValueW(root, key, L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, nullptr,
                     &size) != ERROR_SUCCESS ||
        size == 0)
    {
        return {};
    }
    std::wstring raw(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, key, L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, raw.data(),
                     &size) != ERROR_SUCCESS)
    {
        return {};
    }
    raw.resize(wcsnlen(raw.c_str(), raw.size()));
    const DWORD expandedSize = ExpandEnvironmentStringsW(raw.c_str(), nullptr, 0);
    if (expandedSize == 0)
    {
        return raw;
    }
    std::wstring expanded(expandedSize, L'\0');
    ExpandEnvironmentStringsW(raw.c_str(), expanded.data(), expandedSize);
    expanded.resize(wcsnlen(expanded.c_str(), expanded.size()));
    return expanded;
}

std::string Utf8(const std::wstring& w)
{
    if (w.empty())
    {
        return {};
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Wide(const std::string& s)
{
    if (s.empty())
    {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

}  // namespace
#endif

void PickUpNewlyInstalledTools()
{
#ifdef _WIN32
    static std::mutex s_Mutex;
    std::lock_guard<std::mutex> lock(s_Mutex);
    const std::string machine =
        Utf8(RegistryPath(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"));
    const std::string user = Utf8(RegistryPath(HKEY_CURRENT_USER, L"Environment"));
    const wchar_t* current = _wgetenv(L"PATH");
    const std::string now = current ? Utf8(current) : std::string();
    const std::string merged = MergeSearchPath(MergeSearchPath(now, machine, ';'), user, ';');
    if (merged != now)
    {
        // _wputenv_s, not SetEnvironmentVariableW: getenv (ToolExists) reads
        // the C runtime's copy, which only this keeps in step.
        _wputenv_s(L"PATH", Wide(merged).c_str());
    }
#endif
}

bool PrerequisitesSatisfied(const std::vector<Prerequisite>& results)
{
    for (const auto& p : results)
    {
        if (p.required && !p.ok)
        {
            return false;
        }
    }
    return true;
}

std::vector<std::string> DescribeMissing(const std::vector<Prerequisite>& results)
{
    std::vector<std::string> lines;
    for (const auto& p : results)
    {
        if (p.ok)
        {
            continue;
        }
        lines.push_back((p.required ? "MISSING: " : "optional, missing: ") + p.name);
        lines.push_back("    needed for: " + p.why);
        lines.push_back("    install:    " + p.install);
    }
    return lines;
}

void WarmPrerequisitesInBackground()
{
    std::thread([] { CheckPrerequisites(); }).detach();
}

}  // namespace DekiEditor
