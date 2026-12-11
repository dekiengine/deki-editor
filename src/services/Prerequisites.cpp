#include "Prerequisites.h"
#include <deki-editor/BundledToolchain.h>
#include "PluginToolchain.h"

#include <deki-editor/ShellCommand.h>

#include <array>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <string>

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
    p.name = "GCC 16+ (compiles projects and runs the reflection codegen)";
    p.why = "builds project packages and the plugin, and generates component metadata";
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

#ifdef _WIN32
    const char* cmakeInstall = "winget install Kitware.CMake";
    const char* gitInstall = "winget install Git.Git";
#elif defined(__APPLE__)
    const char* cmakeInstall = "brew install cmake";
    const char* gitInstall = "xcode-select --install";
#else
    const char* cmakeInstall = "sudo apt install cmake";
    const char* gitInstall = "sudo apt install git";
#endif

    results.push_back(CheckReflectionCompiler());
    results.push_back(CheckTool(ResolveTool("cmake"), "configures and drives every project build", cmakeInstall, true));
    // Not required: without git, packages are downloaded from GitHub as zip
    // files (installers/PackageArchive.h). git only adds working clones, for
    // developing a package and pushing it.
    results.push_back(CheckTool("git",
                                "keeps packages as git clones you can edit and push; without it they are downloaded "
                                "as zip files",
                                gitInstall, false));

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
    // Not required: without curl the registry is unreachable, so only
    // packages with an explicit URL can be installed. Everything else works,
    // so this is a warning, not a hard stop.
    results.push_back(CheckTool("curl", "fetches the Deki package registry",
#if defined(__APPLE__)
                                "brew install curl", false));
#else
                                "sudo apt install curl", false));
#endif
    // Not required either: it unpacks the packages downloaded when git is
    // missing, and macOS and most desktop distributions have it.
    results.push_back(CheckTool("unzip", "unpacks packages downloaded without git",
#if defined(__APPLE__)
                                "brew install unzip", false, "-v"));
#else
                                "sudo apt install unzip", false, "-v"));
#endif
#endif

    return results;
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
