#pragma once

// Build prerequisites the editor shells out to.
//
// Building a project drives cmake, a generator, a C++ compiler and curl
// (to reach the registry; Windows uses WinHTTP), and git, which downloads and
// updates packages. Deki is not set up until the required ones are there: the
// hub shows the Setup screen (panels/SetupScreen.h) instead of the projects,
// and no project opens. DEKI_PRETEND_MISSING=git (names, comma-separated)
// reports those as missing, to see that screen on a computer that has them.
// Deki's download carries the compiler, CMake and Ninja; git (and curl on
// Linux) the user installs. A missing tool would
// show up minutes into a build as a CMake or clone error with no hint of the
// cause. The reflection codegen is the sharpest case: it needs GCC 16+ for
// C++26 static reflection, newer than current distros ship.
//
// Checking up front turns that into one clear message.

#include <string>
#include <vector>

namespace DekiEditor
{

struct Prerequisite
{
    std::string name;      // "GCC 16+ (reflection codegen)"
    std::string found;     // resolved path or version; empty when missing
    std::string why;       // what the editor needs it for
    std::string install;   // how to get it, for this platform
    std::string runInstall;  // a command Deki may start for the user to install it; empty: none
    std::string page;        // where to download it by hand; empty: none
    bool required = true;  // false = degraded but usable
    bool ok = false;
};

/// Probes every prerequisite. Runs the tools, so call it on project open,
/// not per frame.
std::vector<Prerequisite> CheckPrerequisites();

/// Runs CheckPrerequisites on a background thread and returns at once. Its
/// tool probes are kept for the session, so the check a project open makes
/// later finds them answered instead of starting a process per tool.
void WarmPrerequisitesInBackground();

/// Windows: adds to this process's PATH the folders Windows' own PATH has
/// gained since Deki started, so a tool installed while it runs (git, from
/// the Setup screen) is found without restarting it. Elsewhere, nothing.
void PickUpNewlyInstalledTools();

/// `current` with the entries of `more` it does not have yet appended, both
/// lists separated by `sep`. Compared ignoring case and a trailing slash on
/// Windows. Exposed for the tests.
std::string MergeSearchPath(const std::string& current, const std::string& more, char sep);

/// True if every *required* prerequisite is present.
bool PrerequisitesSatisfied(const std::vector<Prerequisite>& results);

/// One line per missing tool, for the log or console.
std::vector<std::string> DescribeMissing(const std::vector<Prerequisite>& results);

}  // namespace DekiEditor
