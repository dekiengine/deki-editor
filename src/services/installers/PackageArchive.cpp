#include "PackageArchive.h"

#include <deki-editor/EditorHttpUtils.h>
#include <deki-editor/FileIO.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>

namespace fs = std::filesystem;

namespace DekiEditor::PackageArchive
{

namespace
{

bool IsNamePart(const std::string& s)
{
    if (s.empty() || s == "." || s == "..")
    {
        return false;
    }
    return std::all_of(s.begin(), s.end(),
                       [](char c)
                       {
                           return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.';
                       });
}

// The one directory GitHub's archive puts everything in (<repo>-<ref>).
std::optional<fs::path> SingleTopDirectory(const fs::path& dir)
{
    std::optional<fs::path> found;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec))
    {
        if (found || !entry.is_directory(ec))
        {
            return std::nullopt;
        }
        found = entry.path();
    }
    return found;
}

std::string RelativeName(const fs::path& file, const fs::path& root)
{
    return file.lexically_relative(root).generic_string();
}

}

std::optional<GitHubRepo> ParseGitHubUrl(const std::string& url)
{
    const std::string prefix = "https://github.com/";
    if (url.rfind(prefix, 0) != 0)
    {
        return std::nullopt;
    }
    std::string rest = url.substr(prefix.size());
    while (!rest.empty() && rest.back() == '/')
    {
        rest.pop_back();
    }
    if (rest.size() > 4 && rest.ends_with(".git"))
    {
        rest.resize(rest.size() - 4);
    }
    const size_t slash = rest.find('/');
    if (slash == std::string::npos)
    {
        return std::nullopt;
    }
    GitHubRepo repo{ rest.substr(0, slash), rest.substr(slash + 1) };
    if (!IsNamePart(repo.owner) || !IsNamePart(repo.name))
    {
        return std::nullopt;
    }
    return repo;
}

bool IsCommitId(const std::string& ref)
{
    return ref.size() == 40 &&
           std::all_of(ref.begin(), ref.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
}

std::string ArchiveUrl(const GitHubRepo& repo, const std::string& ref, bool isBranch)
{
    const std::string base = "https://github.com/" + repo.owner + "/" + repo.name + "/archive/";
    if (IsCommitId(ref))
    {
        return base + ref + ".zip";
    }
    return base + (isBranch ? "refs/heads/" : "refs/tags/") + ref + ".zip";
}

std::string ReadZipComment(const fs::path& zipPath)
{
    std::ifstream in(zipPath, std::ios::binary | std::ios::ate);
    if (!in)
    {
        return "";
    }
    const std::streamoff size = in.tellg();
    // The end-of-central-directory record is 22 bytes plus a comment of at
    // most 65535, so it starts within the last 65557 bytes.
    constexpr size_t kRecord = 22;
    const std::streamoff tail = std::min<std::streamoff>(size, static_cast<std::streamoff>(kRecord + 65535));
    if (tail < static_cast<std::streamoff>(kRecord))
    {
        return "";
    }
    std::string bytes(static_cast<size_t>(tail), '\0');
    in.seekg(size - tail);
    in.read(bytes.data(), tail);
    if (!in)
    {
        return "";
    }

    for (size_t pos = bytes.size() - kRecord + 1; pos-- > 0;)
    {
        if (bytes.compare(pos, 4, "PK\x05\x06") != 0)
        {
            continue;
        }
        const auto byteAt = [&](size_t i) { return static_cast<unsigned char>(bytes[pos + i]); };
        const size_t length = byteAt(20) | (byteAt(21) << 8);
        if (pos + kRecord + length != bytes.size())
        {
            continue;
        }
        return bytes.substr(pos + kRecord, length);
    }
    return "";
}

bool Install(const GitHubRepo& repo, const std::string& ref, bool isBranch, const fs::path& packageDir,
             std::string& commit, std::string& error)
{
    std::error_code ec;
    if (fs::exists(packageDir, ec))
    {
        error = packageDir.string() + " is in the way";
        return false;
    }

    // Unpacked next to the package, so the last step is a rename on the same
    // drive, and a failed install leaves only this folder, removed below.
    const fs::path staging = packageDir.parent_path() / (".deki-download-" + packageDir.filename().string());
    DekiEditor::RemoveTree(staging, ec);
    fs::create_directories(staging / "unpacked", ec);
    if (ec)
    {
        error = "Could not create " + staging.string() + ": " + ec.message();
        return false;
    }
    const auto cleanUp = [&staging]
    {
        std::error_code ignored;
        DekiEditor::RemoveTree(staging, ignored);
    };

    const std::string url = ArchiveUrl(repo, ref, isBranch);
    const fs::path zip = staging / "package.zip";
    if (!EditorHttpUtils::DownloadFile(url, zip.string()))
    {
        cleanUp();
        error = "Could not download " + repo.name + " " + ref + " from " + url +
                ". Check the internet connection, then try again.";
        return false;
    }

    commit = ReadZipComment(zip);
    std::transform(commit.begin(), commit.end(), commit.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    if (!IsCommitId(commit))
    {
        cleanUp();
        error = "The download of " + repo.name + " " + ref + " (" + url +
                ") is not a GitHub archive of one commit, so its version cannot be checked.";
        return false;
    }

    std::string extractError;
    if (!EditorHttpUtils::ExtractZip(zip.string(), (staging / "unpacked").string(), nullptr, &extractError))
    {
        cleanUp();
        error = "Could not unpack " + repo.name + " " + ref + ": " + extractError;
        return false;
    }

    const std::optional<fs::path> top = SingleTopDirectory(staging / "unpacked");
    if (!top)
    {
        cleanUp();
        error = "The archive of " + repo.name + " " + ref + " does not hold one folder, as GitHub's archives do.";
        return false;
    }
    if (!DateFilesNow(*top))
    {
        cleanUp();
        error = "Could not set the dates of " + repo.name + "'s files in " + staging.string() +
                ", so a build could keep the previous version's code. Try again.";
        return false;
    }
    fs::rename(*top, packageDir, ec);
    if (ec)
    {
        cleanUp();
        error = "Could not move " + repo.name + " into " + packageDir.string() + ": " + ec.message();
        return false;
    }
    cleanUp();
    return true;
}

bool DateFilesNow(const fs::path& dir)
{
    const fs::file_time_type now = fs::file_time_type::clock::now();
    std::error_code ec;
    bool ok = true;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        std::error_code fileEc;
        if (it->is_symlink(fileEc) || !it->is_regular_file(fileEc))
        {
            continue;
        }
        fs::last_write_time(it->path(), now, fileEc);
        ok = ok && !fileEc;
    }
    return ok && !ec;
}

bool WriteFileList(const fs::path& packageDir)
{
    nlohmann::json files = nlohmann::json::object();
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(packageDir, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        if (!it->is_regular_file(ec))
        {
            continue;
        }
        const std::string name = RelativeName(it->path(), packageDir);
        if (name == kFileListName)
        {
            continue;
        }
        files[name] = EditorHttpUtils::Sha256File(it->path().string());
    }
    if (ec)
    {
        return false;
    }
    std::ofstream out(packageDir / kFileListName, std::ios::binary);
    out << nlohmann::json{ { "files", files } }.dump(1) << "\n";
    return static_cast<bool>(out);
}

std::vector<std::string> EditedFiles(const fs::path& packageDir)
{
    std::vector<std::string> edited;
    std::ifstream in(packageDir / kFileListName, std::ios::binary);
    if (!in)
    {
        return edited;
    }
    const nlohmann::json list = nlohmann::json::parse(in, nullptr, false);
    if (!list.is_object() || !list.contains("files") || !list["files"].is_object())
    {
        return edited;
    }
    for (const auto& [name, hash] : list["files"].items())
    {
        // A name from the file goes no further than this package's folder.
        const fs::path file = (packageDir / fs::path(name)).lexically_normal();
        if (RelativeName(file, packageDir).starts_with(".."))
        {
            continue;
        }
        if (!hash.is_string() || EditorHttpUtils::Sha256File(file.string()) != hash.get<std::string>())
        {
            edited.push_back(name);
        }
    }
    return edited;
}

bool BackUpIfEdited(const fs::path& projectPath, const fs::path& packageDir, const std::string& version,
                    fs::path& backupDir, std::string& error)
{
    backupDir.clear();
    std::error_code ec;
    if (fs::exists(packageDir / ".git", ec) || EditedFiles(packageDir).empty())
    {
        return true;
    }

    std::string label = packageDir.filename().string();
    if (!version.empty())
    {
        label += "-" + version;
    }
    for (char& c : label)
    {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.')
        {
            c = '_';
        }
    }
    const fs::path root = projectPath / "package-backups";
    fs::path target = root / label;
    for (int n = 2; fs::exists(target, ec); ++n)
    {
        target = root / (label + "-" + std::to_string(n));
    }
    fs::create_directories(root, ec);
    fs::copy(packageDir, target, fs::copy_options::recursive, ec);
    if (ec)
    {
        error = "Could not back up the edited package " + packageDir.filename().string() + " to " + target.string() +
                ": " + ec.message();
        return false;
    }
    backupDir = target;
    return true;
}

}
