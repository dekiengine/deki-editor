#include <gtest/gtest.h>

#include "services/installers/PackageArchive.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
namespace PackageArchive = DekiEditor::PackageArchive;

namespace
{

constexpr const char* kCommit = "0123456789abcdef0123456789abcdef01234567";

class PackageArchiveFiles : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_Root = fs::temp_directory_path() / ("deki-package-archive-" + std::to_string(stamp));
        m_Package = m_Root / "packages" / "deki-sample";
        fs::create_directories(m_Package / "src");
        Write(m_Package / "package.json", "{}");
        Write(m_Package / "src" / "Sample.cpp", "int Sample() { return 1; }\n");
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_Root, ec);
    }

    static void Write(const fs::path& file, const std::string& text)
    {
        std::ofstream(file, std::ios::binary) << text;
    }

    fs::path m_Root;
    fs::path m_Package;
};

// An empty zip: only the end-of-central-directory record, with `comment`.
std::string EmptyZipWithComment(const std::string& comment)
{
    std::string zip = "PK\x05\x06";
    zip.append(16, '\0');
    zip.push_back(static_cast<char>(comment.size() & 0xff));
    zip.push_back(static_cast<char>(comment.size() >> 8));
    return zip + comment;
}

}

TEST(PackageArchive, ParsesGitHubUrls)
{
    const auto plain = PackageArchive::ParseGitHubUrl("https://github.com/dekiengine/deki-2d");
    ASSERT_TRUE(plain);
    EXPECT_EQ(plain->owner, "dekiengine");
    EXPECT_EQ(plain->name, "deki-2d");

    const auto withGit = PackageArchive::ParseGitHubUrl("https://github.com/dekiengine/deki-2d.git");
    ASSERT_TRUE(withGit);
    EXPECT_EQ(withGit->name, "deki-2d");

    const auto trailing = PackageArchive::ParseGitHubUrl("https://github.com/dekiengine/deki-2d/");
    ASSERT_TRUE(trailing);
    EXPECT_EQ(trailing->name, "deki-2d");
}

TEST(PackageArchive, RefusesOtherUrls)
{
    EXPECT_FALSE(PackageArchive::ParseGitHubUrl("https://gitlab.com/someone/package"));
    EXPECT_FALSE(PackageArchive::ParseGitHubUrl("http://github.com/dekiengine/deki-2d"));
    EXPECT_FALSE(PackageArchive::ParseGitHubUrl("https://github.com/dekiengine"));
    EXPECT_FALSE(PackageArchive::ParseGitHubUrl("https://github.com/dekiengine/deki-2d/tree/master"));
    EXPECT_FALSE(PackageArchive::ParseGitHubUrl("https://github.com/../deki-2d"));
    EXPECT_FALSE(PackageArchive::ParseGitHubUrl("https://github.com/dekiengine/deki 2d"));
}

TEST(PackageArchive, ArchiveUrlForEachKindOfRef)
{
    const PackageArchive::GitHubRepo repo{ "dekiengine", "deki-2d" };
    EXPECT_EQ(PackageArchive::ArchiveUrl(repo, "0.50.0", false),
              "https://github.com/dekiengine/deki-2d/archive/refs/tags/0.50.0.zip");
    EXPECT_EQ(PackageArchive::ArchiveUrl(repo, "master", true),
              "https://github.com/dekiengine/deki-2d/archive/refs/heads/master.zip");
    EXPECT_EQ(PackageArchive::ArchiveUrl(repo, kCommit, false),
              std::string("https://github.com/dekiengine/deki-2d/archive/") + kCommit + ".zip");
}

TEST(PackageArchive, RecognisesCommitIds)
{
    EXPECT_TRUE(PackageArchive::IsCommitId(kCommit));
    EXPECT_FALSE(PackageArchive::IsCommitId("0.50.0"));
    EXPECT_FALSE(PackageArchive::IsCommitId(std::string(kCommit).substr(1)));
    EXPECT_FALSE(PackageArchive::IsCommitId(std::string(39, 'a') + "g"));
}

TEST_F(PackageArchiveFiles, ReadsTheCommitFromTheZipComment)
{
    const fs::path zip = m_Root / "archive.zip";
    Write(zip, EmptyZipWithComment(kCommit));
    EXPECT_EQ(PackageArchive::ReadZipComment(zip), kCommit);

    Write(zip, EmptyZipWithComment(""));
    EXPECT_EQ(PackageArchive::ReadZipComment(zip), "");

    Write(zip, "not a zip at all");
    EXPECT_EQ(PackageArchive::ReadZipComment(zip), "");

    EXPECT_EQ(PackageArchive::ReadZipComment(m_Root / "missing.zip"), "");
}

// A file of the new version, dated by the archive before the last build, would
// be taken as unchanged by the build.
TEST_F(PackageArchiveFiles, UnpackedFilesAreDatedNow)
{
    const fs::file_time_type commitTime = fs::file_time_type::clock::now() - std::chrono::hours(24 * 30);
    fs::last_write_time(m_Package / "src" / "Sample.cpp", commitTime);
    fs::last_write_time(m_Package / "package.json", commitTime);
    const fs::file_time_type before = fs::file_time_type::clock::now() - std::chrono::minutes(1);

    ASSERT_TRUE(PackageArchive::DateFilesNow(m_Package));

    EXPECT_GT(fs::last_write_time(m_Package / "src" / "Sample.cpp"), before);
    EXPECT_GT(fs::last_write_time(m_Package / "package.json"), before);
}

TEST_F(PackageArchiveFiles, AnUntouchedPackageHasNoEdits)
{
    ASSERT_TRUE(PackageArchive::WriteFileList(m_Package));
    // Build output written into the package later is not an edit.
    fs::create_directories(m_Package / "generated");
    Write(m_Package / "generated" / "Reflection.cpp", "// generated\n");
    EXPECT_TRUE(PackageArchive::EditedFiles(m_Package).empty());

    fs::path backup;
    std::string error;
    ASSERT_TRUE(PackageArchive::BackUpIfEdited(m_Root, m_Package, "0.50.0", backup, error)) << error;
    EXPECT_TRUE(backup.empty());
    EXPECT_FALSE(fs::exists(m_Root / "package-backups"));
}

TEST_F(PackageArchiveFiles, ChangedAndDeletedFilesAreEdits)
{
    ASSERT_TRUE(PackageArchive::WriteFileList(m_Package));
    Write(m_Package / "src" / "Sample.cpp", "int Sample() { return 2; }\n");
    fs::remove(m_Package / "package.json");

    const auto edited = PackageArchive::EditedFiles(m_Package);
    ASSERT_EQ(edited.size(), 2u);
    EXPECT_NE(std::find(edited.begin(), edited.end(), "src/Sample.cpp"), edited.end());
    EXPECT_NE(std::find(edited.begin(), edited.end(), "package.json"), edited.end());
}

TEST_F(PackageArchiveFiles, AnEditedPackageIsBackedUpUnderAFreeName)
{
    ASSERT_TRUE(PackageArchive::WriteFileList(m_Package));
    Write(m_Package / "src" / "Sample.cpp", "int Sample() { return 2; }\n");

    fs::path first;
    std::string error;
    ASSERT_TRUE(PackageArchive::BackUpIfEdited(m_Root, m_Package, "0.50.0", first, error)) << error;
    EXPECT_EQ(first, m_Root / "package-backups" / "deki-sample-0.50.0");
    std::ifstream copied(first / "src" / "Sample.cpp");
    std::string text((std::istreambuf_iterator<char>(copied)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "int Sample() { return 2; }\n");

    fs::path second;
    ASSERT_TRUE(PackageArchive::BackUpIfEdited(m_Root, m_Package, "0.50.0", second, error)) << error;
    EXPECT_EQ(second, m_Root / "package-backups" / "deki-sample-0.50.0-2");
}

TEST_F(PackageArchiveFiles, AFileListCannotPointOutsideThePackage)
{
    Write(m_Package / PackageArchive::kFileListName, R"({"files": {"../../outside.txt": "00"}})");
    Write(m_Root / "outside.txt", "not the package's");
    EXPECT_TRUE(PackageArchive::EditedFiles(m_Package).empty());
}
