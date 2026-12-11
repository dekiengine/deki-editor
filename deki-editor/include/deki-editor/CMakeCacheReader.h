#pragma once

#include <deki-editor/EditorExport.h>

// Reads one variable out of a CMakeCache.txt. The editor's own cache records
// where its build put things (the engine path it was configured with, the
// FetchContent folder holding the third-party sources), so project builds
// ask it instead of assuming the layout.

#include <string>

namespace DekiEditor
{

/// Value of `name` in <buildDir>/CMakeCache.txt, i.e. the text after '=' on
/// the `name:TYPE=value` line. "" when the cache or the entry is missing.
DEKI_EDITOR_API std::string ReadCMakeCacheVar(const std::string& buildDir, const std::string& name);

/// Value of the path entry `name` in <buildDir>/CMakeCache.txt, at its place
/// now. A cache records the folder it was written in (CMAKE_CACHEFILE_DIR);
/// when <buildDir> is somewhere else, the build folder or the checkout around
/// it was moved or copied, and the value is followed there as
/// RelocateRecordedPath (PathRelocation.h) does. "" when the cache or the
/// entry is missing.
DEKI_EDITOR_API std::string ReadCMakeCachePath(const std::string& buildDir, const std::string& name);

}  // namespace DekiEditor
