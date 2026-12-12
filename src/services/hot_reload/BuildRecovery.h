#pragma once

#include <string>

// How a project build gets back on its feet when its build folder no longer
// fits: a cache that is gone or empty, one written by an editor that has
// since moved, or one CMake refuses for another compiler or generator.

namespace DekiEditor
{

// What to do after a compile step failed.
enum class CompileRecovery
{
    // A real build error: report it.
    None,
    // Ninja's own CMake re-run failed. Configure with the editor's full
    // command, then compile again; the build folder is kept.
    Reconfigure,
    // The build folder has no usable cache. Empty it, configure, then compile
    // again.
    WipeAndReconfigure,
};

// Whether a failed compile step can be recovered, from its output and whether
// the build folder still holds a CMakeCache.txt.
CompileRecovery CompileFailureRecovery(const std::string& output, bool cacheExists);

// Whether a failed configure's output says the build folder belongs to another
// generator, compiler or editor, so emptying it and configuring once more
// works.
bool IsStaleCacheConfigureError(const std::string& output);

// The first tool <buildDir>/CMakeCache.txt names (CMake itself, ninja or a
// compiler) whose file is gone, as "KEY (path)". Empty when every tool is
// there, or there is no cache. The editor's folder moving or being replaced
// leaves such a cache, and nothing built from it can run.
std::string CMakeCacheMissingTool(const std::string& buildDir);

}  // namespace DekiEditor
