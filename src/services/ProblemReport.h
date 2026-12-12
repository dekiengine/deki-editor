#pragma once

// ProblemReport: one zip file a user sends when something goes wrong
// (Help > Save a Problem Report): the editor's logs, what the machine is and
// what the editor found on it, and the open project's package lists and build
// folder. Nothing is sent anywhere; the user decides who gets the file.
//
// It holds none of the project's assets, code or settings (settings can hold
// a WiFi password), and every file in it is scrubbed (ScrubReportText): the
// user's name, home folder, computer name and project folder, and anything
// shaped like a password, token, key, email address, network name or address.

#include <string>
#include <vector>

namespace DekiEditor
{

struct ZipEntry
{
    // the path inside the zip, '/' between folders
    std::string name;
    std::string data;
};

/// What ScrubReportText hides by name. ScrubNamesFor fills it from the
/// machine and the project.
struct ScrubNames
{
    // the home folder, as the system gives it
    std::string home;
    // the account's names: the login name and the home folder's own name
    std::vector<std::string> users;
    // the computer's names and its domain
    std::vector<std::string> computers;
    // the project folder
    std::string project;
    // the project's names: its folder's own name and deki.json's "name"
    std::vector<std::string> projectNames;
    // the folders and names of the other projects on the editor's list
    std::vector<std::string> otherProjects;
    std::vector<std::string> otherProjectNames;
    // the folders editors are installed in: this one, and the one the
    // project was last built with
    std::vector<std::string> editors;
};

ScrubNames ScrubNamesFor(const std::string& projectPath);

/// `text` with private things replaced by a placeholder:
/// - the project folder by <project>, the other projects' by <other project>,
///   the editor's by <editor> and the home folder by %USERPROFILE% (~
///   elsewhere), in every way a path is written (with \, with / and with \\
///   as JSON and CMake's logs escape it);
/// - the user's, the computer's and the projects' names by <user>,
///   <computer>, <project name> and <other project>, as whole words; a name
///   that is a common word ("admin", "demo") or under 2 letters is left;
/// - the value after a key like password, token, secret, key, auth, ssid,
///   cookie or credential (= or :), and quoted text on a [wifi] or SSID line,
///   by <hidden>;
/// - credentials and the query in a URL, and the host and repository of one
///   that is not a public host Deki uses, by <hidden>, <host> and
///   <owner>/<repo>;
/// - email, IPv4 (but loopback) and MAC addresses, and access tokens by their
///   shape (ghp_, github_pat_, glpat-, sk-, xox?-, AKIA, AIza), by <email>,
///   <ip>, <mac> and <token>.
std::string ScrubReportText(const std::string& text, const ScrubNames& names);

/// Writes `entries` to `path` as a zip of stored (uncompressed) files, which
/// Windows Explorer, macOS and unzip all open. False, with why, when the file
/// cannot be written or the zip would pass 4 GB.
bool WriteStoredZip(const std::string& path, const std::vector<ZipEntry>& entries, std::string& error);

/// The text of the report's system.txt: the editor's version, the system
/// (version, language, code page, long paths, processors, memory), the tools
/// the editor uses and where it found them, and for `projectPath`, when not
/// empty, its folder, free space and build folder.
std::string DescribeSystem(const std::string& projectPath);

/// Everything a report holds, for `projectPath` (empty: no project open),
/// every file's name and text scrubbed.
std::vector<ZipEntry> CollectProblemReport(const std::string& projectPath);

/// Where a report is saved: the Desktop, else the home folder.
std::string ProblemReportFolder();

/// Saves the report in `folder` as deki-problem-report-<date>-<time>.zip, its
/// path in `zipPath`. False, with why, when it could not be written.
bool SaveProblemReport(const std::string& projectPath, const std::string& folder, std::string& zipPath,
                       std::string& error);

}  // namespace DekiEditor
