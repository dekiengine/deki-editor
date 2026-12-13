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
    // What happened, as one sentence. Empty when there is nothing to add to
    // the compiler's own errors (an error in the project's code).
    std::string what;
    // What to do about it.
    std::string todo;

    bool Empty() const { return what.empty(); }
    // Both sentences as one line.
    std::string Line() const { return todo.empty() ? what : what + " " + todo; }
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

// A failed build's output, explained. Empty when the output is the project's
// own code failing to compile, which the compiler's lines say best.
BuildHelp ExplainBuildFailure(const std::string& output, const BuildPlace& place);

}  // namespace DekiEditor
