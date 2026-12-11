#pragma once

#include <deki-editor/EditorExport.h>

// Comparing paths, and following a folder that was moved after absolute
// paths into it were written down.
//
// A CMake cache is the usual case: it records the folder it was written in
// (CMAKE_CACHEFILE_DIR) next to absolute paths under that folder and its
// neighbours. When the cache is read somewhere else, the folder it records
// and the folder it is in now tell how everything moved.
//
// The comparisons are lexical: nothing is resolved on disk, so a path that no
// longer exists compares the same way as one that does.

#include <filesystem>

namespace DekiEditor
{

/// True when `a` and `b` name the same place: both made absolute and
/// normalised, a trailing separator ignored, and on Windows compared without
/// regard to case or separator style. Empty paths are never the same place.
DEKI_EDITOR_API bool SamePath(const std::filesystem::path& a, const std::filesystem::path& b);

/// True when `path` is `root` or lies inside it, compared as SamePath does.
DEKI_EDITOR_API bool IsSameOrInside(const std::filesystem::path& path, const std::filesystem::path& root);

/// Where `path`, written down while a folder was at `recordedDir`, is now that
/// the folder is at `actualDir`.
///
/// A path inside `recordedDir` moved with it and is returned at the same place
/// under `actualDir`. A path outside it only follows when it no longer exists
/// and does exist after the widest move the two folders allow: the folder
/// names they end in alike are dropped, so C:/work/deki/build recorded and
/// D:/deki/build actual move C:/work to D:/, and a gone C:/work/deki/packages
/// becomes D:/deki/packages. Anything else, including a path that still
/// exists, is returned unchanged.
DEKI_EDITOR_API std::filesystem::path RelocateRecordedPath(const std::filesystem::path& path,
                                                           const std::filesystem::path& recordedDir,
                                                           const std::filesystem::path& actualDir);

}  // namespace DekiEditor
