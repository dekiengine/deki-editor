#pragma once

// BuildTreeRelocation: lets a project, or the checkout the editor runs from,
// be moved or copied by hand and still build.
//
// Nothing the editor writes into a project's own files is absolute (see
// ProjectPaths.h). The CMake trees under generated/build are the exception:
// CMake keeps absolute paths in each cache and in the Ninja files, and a tree
// configured in one place fails to build in another ("CMakeCache.txt
// directory is different"), or keeps compiling the engine sources it was
// pointed at before.
//
// These trees are disposable, so a tree that no longer fits where things are
// is removed when the project is opened, before anything builds, and the
// next build makes it again:
//   - The project moved: all of generated/build. Its cache names another
//     folder (CMAKE_CACHEFILE_DIR).
//   - The engine moved: the firmware trees (generated/build/<platform>/build).
//     They compile engine sources by absolute path, and only the desktop
//     cache's DEKI_ENGINE_PATH remembers which. The desktop tree itself
//     reconfigures on its own when the editor's locations change
//     (HotReloadService).
//   - A firmware tree whose own cache, or a sub-build's (an ESP-IDF
//     bootloader), names another folder, whatever the desktop tree says.
//
// Free functions over a project folder, with no editor state, so they can be
// tested against a temporary folder.

#include <filesystem>
#include <string>
#include <vector>

namespace DekiEditor
{

/// What ResetMovedBuildTrees removed, and why.
struct BuildTreeReset
{
    /// The trees removed, in the order they were removed.
    std::vector<std::filesystem::path> removed;
    /// One sentence for the log saying what moved. Empty when nothing did.
    std::string reason;
    /// A tree that should have gone but could not be removed (a file in use),
    /// with the error. Empty when everything went.
    std::string failure;
};

/// Removes the CMake trees under <projectRoot>/generated/build that were made
/// for another location of the project or of `enginePath` (the engine the
/// editor builds against now). An empty `enginePath` skips the engine check.
BuildTreeReset ResetMovedBuildTrees(const std::filesystem::path& projectRoot, const std::filesystem::path& enginePath);

}  // namespace DekiEditor
