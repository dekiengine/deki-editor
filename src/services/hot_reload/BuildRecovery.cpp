#include "BuildRecovery.h"

#include <deki-editor/CMakeCacheReader.h>

#include <filesystem>
#include <system_error>

namespace DekiEditor
{

namespace
{

bool Has(const std::string& text, const char* needle)
{
    return text.find(needle) != std::string::npos;
}

}  // namespace

CompileRecovery CompileFailureRecovery(const std::string& output, bool cacheExists)
{
    // "cmake --build" on a folder without a cache says "not a CMake build
    // directory (missing CMakeCache.txt)"; on an emptied cache file, "could
    // not find CMAKE_GENERATOR in Cache". Both are fixed only by a configure,
    // which the build skipped because the cache was there when it started.
    if (!cacheExists || Has(output, "not a CMake build directory") ||
        Has(output, "could not find CMAKE_GENERATOR in Cache"))
    {
        return CompileRecovery::WipeAndReconfigure;
    }
    // Ninja re-runs CMake itself when an input changed, with the command the
    // cache recorded. That fails when the recorded CMake is gone, or when the
    // re-run lacks what only the editor's command passes in.
    if (Has(output, "rebuilding 'build.ninja': subcommand failed"))
    {
        return CompileRecovery::Reconfigure;
    }
    return CompileRecovery::None;
}

bool IsStaleCacheConfigureError(const std::string& output)
{
    return (Has(output, "CMakeCache.txt") && Has(output, "different")) ||
           Has(output, "does not match the generator used") || Has(output, "require your cache to be deleted") ||
           Has(output, "DEKI_EDITOR_DIR must be supplied") ||
           Has(output, "is not a full path to an existing compiler tool") ||
           Has(output, "is not a full path and was not found in the PATH") ||
           Has(output, "could not find CMAKE_GENERATOR in Cache") || Has(output, "CMAKE_MAKE_PROGRAM is not set") ||
           Has(output, "unable to find a build program corresponding to");
}

std::string CMakeCacheMissingTool(const std::string& buildDir)
{
    namespace fs = std::filesystem;
    for (const char* key : { "CMAKE_COMMAND", "CMAKE_MAKE_PROGRAM", "CMAKE_CXX_COMPILER", "CMAKE_C_COMPILER" })
    {
        const std::string value = ReadCMakeCacheVar(buildDir, key);
        if (value.empty())
        {
            continue;
        }
        // CMake writes the cache in UTF-8, so a folder name in Greek or
        // Japanese is read as such, not in the system code page.
        const fs::path tool(std::u8string(value.begin(), value.end()));
        // A bare name is looked up on PATH, not checked here.
        if (!tool.is_absolute())
        {
            continue;
        }
        std::error_code ec;
        if (!fs::exists(tool, ec) && !ec)
        {
            return std::string(key) + " (" + value + ")";
        }
    }
    return {};
}

}  // namespace DekiEditor
