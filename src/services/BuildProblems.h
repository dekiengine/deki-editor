#pragma once

// The lines of a build's output that say why it failed: a compiler's or a
// linker's errors, among the thousands of lines around them. A failed build
// shows these first, so nobody has to scroll its output to find them.

#include <string>

namespace DekiEditor
{

/// Whether `line` of a build's output is a compiler's or linker's error
/// (GCC, Clang, MSVC, ld), not a warning or a note.
inline bool IsBuildProblem(const std::string& line)
{
    for (const char* mark : { ": error:", ": fatal error:", ": error C", ": fatal error C", ": error LNK",
                              "undefined reference to", "multiple definition of", "cannot find -l" })
    {
        if (line.find(mark) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

/// A problem line as a person reads it: the file without its folders, the
/// line without the column, then what is wrong. "C:/game/src/Hero.cpp:12:5:
/// error: 'x' was not declared" becomes "Hero.cpp:12: 'x' was not declared".
/// A line with no file in it (a linker's) comes back trimmed.
inline std::string ShortBuildProblem(const std::string& line)
{
    auto trimmed = [](std::string s)
    {
        const size_t first = s.find_first_not_of(" \t\r\n");
        const size_t last = s.find_last_not_of(" \t\r\n");
        return first == std::string::npos ? std::string() : s.substr(first, last - first + 1);
    };
    size_t at = line.find(": fatal error:");
    size_t markLength = sizeof(": fatal error:") - 1;
    if (at == std::string::npos)
    {
        at = line.find(": error:");
        markLength = sizeof(": error:") - 1;
    }
    if (at == std::string::npos)
    {
        return trimmed(line);
    }
    std::string where = line.substr(0, at);
    const size_t slash = where.find_last_of("/\\");
    if (slash != std::string::npos)
    {
        where = where.substr(slash + 1);
    }
    // "File.cpp:12:5" loses its column; "File.cpp:12" and "File.cpp" stay.
    const size_t firstColon = where.find(':');
    if (firstColon != std::string::npos)
    {
        const size_t secondColon = where.find(':', firstColon + 1);
        if (secondColon != std::string::npos)
        {
            where = where.substr(0, secondColon);
        }
    }
    where = trimmed(where);
    const std::string what = trimmed(line.substr(at + markLength));
    return where.empty() ? what : where + ": " + what;
}

}
