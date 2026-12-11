#include "BuildTreeRelocation.h"

#include <deki-editor/CMakeCacheReader.h>
#include <deki-editor/FileIO.h>
#include <deki-editor/PathRelocation.h>
#include <deki-editor/build/ProjectPaths.h>

namespace fs = std::filesystem;

namespace DekiEditor
{

namespace
{

/// The folder the CMake cache in `dir` was written in, or "" without one.
std::string RecordedCacheDir(const fs::path& dir)
{
    return ReadCMakeCacheVar(dir.string(), "CMAKE_CACHEFILE_DIR");
}

/// True when the cache in `dir` was written in another folder.
bool CacheWrittenElsewhere(const fs::path& dir)
{
    const std::string recorded = RecordedCacheDir(dir);
    return !recorded.empty() && !SamePath(recorded, dir);
}

/// True when a firmware tree, or one of the sub-builds in the folders right
/// under it (ESP-IDF's bootloader, Tactility's cmake-build-<chip>), has a
/// cache written in another folder.
bool FirmwareTreeMoved(const fs::path& tree)
{
    if (CacheWrittenElsewhere(tree))
    {
        return true;
    }
    std::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(tree, ec))
    {
        if (entry.is_directory(ec) && CacheWrittenElsewhere(entry.path()))
        {
            return true;
        }
    }
    return false;
}

/// The firmware trees under the desktop tree: <platform>/build for each
/// platform folder that has one.
std::vector<fs::path> FirmwareTrees(const fs::path& buildDir)
{
    std::vector<fs::path> trees;
    std::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(buildDir, ec))
    {
        const fs::path tree = entry.path() / "build";
        if (entry.is_directory(ec) && !IsLinkOrJunction(entry.path()) && fs::is_directory(tree, ec))
        {
            trees.push_back(tree);
        }
    }
    return trees;
}

void Remove(const fs::path& tree, BuildTreeReset& reset)
{
    std::error_code ec;
    if (RemoveTree(tree, ec))
    {
        reset.removed.push_back(tree);
    }
    else if (reset.failure.empty())
    {
        reset.failure = tree.generic_string() + ": " + ec.message();
    }
}

}  // namespace

BuildTreeReset ResetMovedBuildTrees(const fs::path& projectRoot, const fs::path& enginePath)
{
    BuildTreeReset reset;
    const fs::path buildDir = ProjectPaths::Build(projectRoot.string());
    std::error_code ec;
    if (!fs::is_directory(buildDir, ec) || IsLinkOrJunction(buildDir))
    {
        return reset;
    }

    if (const std::string recorded = RecordedCacheDir(buildDir); !recorded.empty() && !SamePath(recorded, buildDir))
    {
        reset.reason = "the project was built at " + fs::path(recorded).parent_path().parent_path().generic_string() +
                       "; its build folder is made again here";
        Remove(buildDir, reset);
        return reset;
    }

    const std::string recordedEngine = ReadCMakeCacheVar(buildDir.string(), "DEKI_ENGINE_PATH");
    const bool engineMoved = !enginePath.empty() && !recordedEngine.empty() && !SamePath(recordedEngine, enginePath);
    for (const fs::path& tree : FirmwareTrees(buildDir))
    {
        if (engineMoved || FirmwareTreeMoved(tree))
        {
            Remove(tree, reset);
        }
    }
    if (!reset.removed.empty() || !reset.failure.empty())
    {
        reset.reason = engineMoved ? "the engine moved from " + fs::path(recordedEngine).generic_string() +
                                         "; firmware builds start again"
                                   : "a firmware build folder was made somewhere else; it starts again";
    }
    return reset;
}

}  // namespace DekiEditor
