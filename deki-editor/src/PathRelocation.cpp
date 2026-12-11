#include <deki-editor/PathRelocation.h>

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace DekiEditor
{

namespace
{

/// The parts of `path` made absolute and normalised: the root name (a drive,
/// or "" on POSIX) first, then one entry per folder or file name.
std::vector<std::string> Components(const fs::path& path)
{
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec)
    {
        absolute = path;
    }
    absolute = absolute.lexically_normal();

    std::vector<std::string> parts;
    parts.push_back(absolute.root_name().generic_string());
    for (const fs::path& part : absolute.relative_path())
    {
        if (!part.empty())
        {
            parts.push_back(part.generic_string());
        }
    }
    return parts;
}

bool SameComponent(const std::string& a, const std::string& b)
{
#ifdef _WIN32
    auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return lower(x) == lower(y); });
#else
    return a == b;
#endif
}

/// True when `prefix` is `parts` or its leading part.
bool StartsWith(const std::vector<std::string>& parts, const std::vector<std::string>& prefix)
{
    if (prefix.size() > parts.size())
    {
        return false;
    }
    return std::equal(prefix.begin(), prefix.end(), parts.begin(), SameComponent);
}

/// The path made of `parts` (as Components gives them).
fs::path Join(const std::vector<std::string>& parts, size_t count)
{
    if (parts.empty() || count == 0)
    {
        return {};
    }
    fs::path joined = fs::path(parts.front()) / "/";
    for (size_t i = 1; i < count; ++i)
    {
        joined /= parts[i];
    }
    return joined.lexically_normal();
}

/// `path` re-rooted from `from` to `to`, when it lies inside `from`.
std::optional<fs::path> Rebase(const fs::path& path, const fs::path& from, const fs::path& to)
{
    const std::vector<std::string> parts = Components(path);
    const std::vector<std::string> fromParts = Components(from);
    if (!StartsWith(parts, fromParts))
    {
        return std::nullopt;
    }
    fs::path rebased = to;
    for (size_t i = fromParts.size(); i < parts.size(); ++i)
    {
        rebased /= parts[i];
    }
    return rebased.lexically_normal();
}

struct FolderMove
{
    fs::path from;
    fs::path to;
};

/// The widest move from `recorded` to `actual`: the folder names the two end
/// in alike are dropped from both. The root is always kept, so the widest move
/// is between two drives.
FolderMove WidestMove(const fs::path& recorded, const fs::path& actual)
{
    const std::vector<std::string> from = Components(recorded);
    const std::vector<std::string> to = Components(actual);
    size_t shared = 0;
    while (shared + 1 < from.size() && shared + 1 < to.size() &&
           SameComponent(from[from.size() - 1 - shared], to[to.size() - 1 - shared]))
    {
        ++shared;
    }
    return { Join(from, from.size() - shared), Join(to, to.size() - shared) };
}

}  // namespace

bool SamePath(const fs::path& a, const fs::path& b)
{
    if (a.empty() || b.empty())
    {
        return false;
    }
    const std::vector<std::string> left = Components(a);
    const std::vector<std::string> right = Components(b);
    return left.size() == right.size() && StartsWith(left, right);
}

bool IsSameOrInside(const fs::path& path, const fs::path& root)
{
    if (path.empty() || root.empty())
    {
        return false;
    }
    return StartsWith(Components(path), Components(root));
}

fs::path RelocateRecordedPath(const fs::path& path, const fs::path& recordedDir, const fs::path& actualDir)
{
    if (path.empty() || recordedDir.empty() || actualDir.empty() || SamePath(recordedDir, actualDir))
    {
        return path;
    }

    if (std::optional<fs::path> moved = Rebase(path, recordedDir, actualDir))
    {
        return *moved;
    }

    // Outside the folder that moved, the move is only a guess: C:/dkt/x moved
    // to D:/dkt/x says nothing about C:/msys64. So only a path that is gone is
    // followed, and only to a place that is there.
    std::error_code ec;
    if (fs::exists(path, ec))
    {
        return path;
    }
    const FolderMove widest = WidestMove(recordedDir, actualDir);
    if (std::optional<fs::path> moved = Rebase(path, widest.from, widest.to); moved && fs::exists(*moved, ec))
    {
        return *moved;
    }
    return path;
}

}  // namespace DekiEditor
