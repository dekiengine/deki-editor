#pragma once

// Installs a package from GitHub's zip archive of one commit, for machines
// without git.
//
// A package is normally a git clone. Someone who only wants to make a game has
// no git, and asking them to install it before their first project builds is
// where most first installs stopped. GitHub serves every commit, tag and
// branch as a zip over HTTPS, and writes the commit's id as the archive's
// comment, so a download is as exact as a clone: the lock's commit is fetched
// by id, and a tag's commit is read back from the archive.
//
// What a zip install lacks is history: no branches, nothing to push. Files
// edited in one would be lost when the version changes, so the install keeps a
// list of what it unpacked (FileListName) and an edited package is copied to a
// backup before it is replaced or removed (BackUpIfEdited).

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace DekiEditor::PackageArchive
{

struct GitHubRepo
{
    std::string owner;
    std::string name;
};

/// owner/name of an https://github.com/owner/name[.git] URL, or nothing for
/// any other host or shape.
std::optional<GitHubRepo> ParseGitHubUrl(const std::string& url);

/// Whether `ref` is a full commit id (40 lowercase or uppercase hex digits).
bool IsCommitId(const std::string& ref);

/// The zip of `ref` in `repo`: a commit id, a branch (`isBranch`) or a tag.
std::string ArchiveUrl(const GitHubRepo& repo, const std::string& ref, bool isBranch);

/// The comment of a zip file, which GitHub sets to the archived commit's id.
/// Empty when the file is not a zip or has no comment.
std::string ReadZipComment(const std::filesystem::path& zipPath);

/// Downloads `ref` of `repo` and unpacks it as `packageDir`, which must not
/// exist yet. Sets `commit` to the commit the archive holds. On failure,
/// nothing is left behind and `error` says why in words a user can act on.
bool Install(const GitHubRepo& repo, const std::string& ref, bool isBranch, const std::filesystem::path& packageDir,
             std::string& commit, std::string& error);

/// Dates every file under `dir` now, as a clone does. Unpacking keeps each
/// file's date from the archive, the commit's, which is older than what the
/// previous version built: the build would take a changed file as unchanged
/// and keep the old version's code. False when a file could not be dated.
bool DateFilesNow(const std::filesystem::path& dir);

/// The file in a zip-installed package listing what was unpacked, with each
/// file's SHA-256.
inline constexpr const char* kFileListName = ".deki-package-files.json";

/// Records every file in `packageDir` and its SHA-256 in kFileListName.
bool WriteFileList(const std::filesystem::path& packageDir);

/// Files from the list that were changed or deleted since the install.
/// Files added since (build output) do not count. Empty when there is no list.
std::vector<std::string> EditedFiles(const std::filesystem::path& packageDir);

/// When the zip-installed package in `packageDir` has edited files, copies it
/// whole to <project>/package-backups/<name>-<version>/ (a free name) and sets
/// `backupDir`. Returns false only when the copy failed; the package must then
/// be left as it is.
bool BackUpIfEdited(const std::filesystem::path& projectPath, const std::filesystem::path& packageDir,
                    const std::string& version, std::filesystem::path& backupDir, std::string& error);

}
