#pragma once

#include <string>
#include <vector>

// A failed build in plain words: what happened and what to do about it, for
// someone who has never seen a compiler. The compiler's own lines still follow
// in the Console; this is the sentence above them.

namespace DekiEditor
{

struct BuildHelp
{
    // What happened, as one sentence, in English: for the log file, the
    // tools and the tests. Empty only when the build printed nothing at all.
    std::string what;
    // What to do about it, in English.
    std::string todo;
    // The same two in the editor's language, for the screen. Empty when the
    // sentences were not made by BuildHelp.cpp; ShownLine() then gives the
    // English.
    std::string whatShown;
    std::string todoShown;
    // The failure is an error in the project's own code: its author is at
    // work on it, so it is said in the Console without a notice on top.
    bool ownCode = false;

    bool Empty() const { return what.empty(); }
    // Both sentences as one line, in English.
    std::string Line() const { return todo.empty() ? what : what + " " + todo; }
    // Both sentences as one line, in the editor's language.
    std::string ShownLine() const
    {
        if (whatShown.empty())
        {
            return Line();
        }
        return todoShown.empty() ? whatShown : whatShown + " " + todoShown;
    }
};

// What was being built when it failed: the advice differs.
enum class BuildKind
{
    // The project's code, built by the editor as it is saved.
    Code,
    // The game for a board or the desktop, from the Build panel.
    Device,
    // Sending a built game to a board.
    Deploy,
};

// Where a build runs, as far as it decides whether the build can work.
struct BuildPlace
{
    // The project's folder, in UTF-8.
    std::string projectPath;
    // The folder the editor runs from, in UTF-8.
    std::string editorDir;
    // Whether the linker and its fellows read paths as UTF-8 (see
    // ToolsReadAnyPath). With that, a folder name in any language builds.
    bool toolsReadAnyPath = false;
    BuildKind kind = BuildKind::Code;
};

// Whether the program at `linkerPath` (a full path, or a name to find on
// PATH) reads its paths as UTF-8, by the activeCodePage setting in its
// manifest. The bundled toolchain's programs are given it when the editor is
// packaged (tools/set-utf8-codepage.ps1); a stock MinGW's linker has none.
// Always true off Windows.
bool ToolsReadAnyPath(const std::string& linkerPath);

// Whether the build tools can read every letter of `utf8Path`. On Windows the
// compiler and linker take paths in the system's code page, so a Greek folder
// name on a Western Windows reaches them as question marks. Always true
// elsewhere.
bool FitsSystemCodePage(const std::string& utf8Path);

// The same for a given Windows code page (1252 Western, 1253 Greek, 65001
// UTF-8).
bool FitsCodePage(const std::string& utf8Path, unsigned int codePage);

// Whether `path` is inside a folder Windows empties or keeps for a program:
// its temp folder (an editor started from inside the ZIP runs from there).
bool IsTemporaryFolder(const std::string& path);

// What about the project's and the editor's folders will keep a build from
// working, found before any build runs. Empty when both are fine.
std::vector<BuildHelp> CheckBuildPlace(const BuildPlace& place);

// What keeps `builderName`'s own tools from building the project where it is,
// found before a device build starts. Empty when nothing does.
// `buildsInAnyFolder` is the backend's word (ITargetBuilder::BuildsInAnyFolder).
// `toolFolders` are the other folders those tools read: where Deki installs
// them and where the editor is. They are under the user's own folder, so a
// user name in another language stops them wherever the project is.
BuildHelp CheckDevicePlace(const std::string& projectPath, const std::string& builderName, bool buildsInAnyFolder,
                           const std::vector<std::string>& toolFolders = {});

// A warning, before a device build starts, when its paths will be longer
// than Windows lets most programs use: `longestPath` is the backend's
// estimate (ITargetBuilder::LongestBuildPath), `longPathsOn` whether
// Windows' long paths option is on (LongPathsOn). Empty when there is
// nothing to say. A warning, not a stop: the length is an estimate.
BuildHelp CheckDevicePathLength(const std::string& projectPath, const std::string& builderName, size_t longestPath,
                                bool longPathsOn);

// Whether Windows' long paths option (LongPathsEnabled) is on. Always true
// elsewhere.
bool LongPathsOn();

// The same for the editor's folder alone, for the first screen, before any
// project is chosen. `place.projectPath` is not read.
std::vector<BuildHelp> CheckEditorPlace(const BuildPlace& place);

// A failed build's output, explained: an error in the project's code by its
// file, line and message, anything else by what went wrong and what to do.
// Empty only for an empty output.
BuildHelp ExplainBuildFailure(const std::string& output, const BuildPlace& place);

}  // namespace DekiEditor
