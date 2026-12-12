// The zip a user sends with a problem, and what goes in it (ProblemReport.h).

#include <gtest/gtest.h>

#include "services/ProblemReport.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace DekiEditor;
namespace fs = std::filesystem;

namespace
{

uint32_t Get16(const std::string& s, size_t at)
{
    return static_cast<uint8_t>(s[at]) | (static_cast<uint8_t>(s[at + 1]) << 8);
}

uint32_t Get32(const std::string& s, size_t at)
{
    return Get16(s, at) | (Get16(s, at + 2) << 16);
}

struct ReadEntry
{
    std::string name;
    std::string data;
    uint32_t crc = 0;
    uint32_t flags = 0;
};

// Reads the zip as an unzip tool does: from the end record, through the
// central directory, to each file's local header.
std::vector<ReadEntry> ReadZip(const std::string& zip)
{
    std::vector<ReadEntry> out;
    if (zip.size() < 22)
    {
        return out;
    }
    const size_t end = zip.size() - 22;
    if (Get32(zip, end) != 0x06054b50)
    {
        return out;
    }
    const uint32_t count = Get16(zip, end + 10);
    size_t at = Get32(zip, end + 16);
    for (uint32_t i = 0; i < count; ++i)
    {
        if (Get32(zip, at) != 0x02014b50)
        {
            return {};
        }
        ReadEntry e;
        e.flags = Get16(zip, at + 8);
        e.crc = Get32(zip, at + 16);
        const uint32_t size = Get32(zip, at + 20);
        const uint32_t nameLength = Get16(zip, at + 28);
        const uint32_t local = Get32(zip, at + 42);
        e.name = zip.substr(at + 46, nameLength);
        if (Get32(zip, local) != 0x04034b50 || Get16(zip, local + 8) != 0)
        {
            return {};
        }
        const size_t dataAt = local + 30 + Get16(zip, local + 26) + Get16(zip, local + 28);
        e.data = zip.substr(dataAt, size);
        out.push_back(e);
        at += 46 + nameLength + Get16(zip, at + 30) + Get16(zip, at + 32);
    }
    return out;
}

std::string ReadAll(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void WriteText(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

class ProblemReportTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const std::string seed = std::to_string(::testing::UnitTest::GetInstance()->random_seed());
        m_Dir = fs::temp_directory_path() / ("deki-problem-report-test-" + seed);
        fs::remove_all(m_Dir);
        fs::create_directories(m_Dir);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_Dir, ec);
    }

    fs::path m_Dir;
};

const ReadEntry* Find(const std::vector<ReadEntry>& entries, const std::string& name)
{
    auto it = std::find_if(entries.begin(), entries.end(), [&](const ReadEntry& e) { return e.name == name; });
    return it == entries.end() ? nullptr : &*it;
}

}  // namespace

TEST_F(ProblemReportTest, AZipHoldsEachFileWithItsNameDataAndChecksum)
{
    const std::string zipPath = (m_Dir / "out.zip").string();
    std::string error;
    ASSERT_TRUE(
        WriteStoredZip(zipPath, { { "a.txt", "123456789" }, { "folder/b.log", std::string("x\0y", 3) } }, error))
        << error;

    const std::vector<ReadEntry> entries = ReadZip(ReadAll(zipPath));
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].name, "a.txt");
    EXPECT_EQ(entries[0].data, "123456789");
    // The standard check value of CRC-32 for "123456789".
    EXPECT_EQ(entries[0].crc, 0xCBF43926u);
    EXPECT_EQ(entries[1].name, "folder/b.log");
    EXPECT_EQ(entries[1].data, std::string("x\0y", 3));
    // Names are marked UTF-8, so a Greek or Chinese file name opens right.
    EXPECT_TRUE(entries[0].flags & 0x0800);
}

TEST_F(ProblemReportTest, AnEmptyZipIsStillAZip)
{
    const std::string zipPath = (m_Dir / "empty.zip").string();
    std::string error;
    ASSERT_TRUE(WriteStoredZip(zipPath, {}, error)) << error;
    EXPECT_EQ(ReadAll(zipPath).size(), 22u);
}

TEST_F(ProblemReportTest, AZipThatCannotBeWrittenSaysWhy)
{
    std::string error;
    EXPECT_FALSE(WriteStoredZip((m_Dir / "no-such-folder" / "out.zip").string(), { { "a", "b" } }, error));
    EXPECT_NE(error.find("cannot write"), std::string::npos);
}

TEST_F(ProblemReportTest, TheReportHasThePackageListsButNotTheSettingsOrAssets)
{
    const fs::path project = m_Dir / "my-game";
    WriteText(project / "deki.json", "{\"name\":\"my-game\"}");
    WriteText(project / "deki-packages.json", "{\"packages\":{}}");
    WriteText(project / "packages" / "deki-audio" / "package.json", "{\"version\":\"0.50.0\"}");
    WriteText(project / "packages" / "deki-audio" / "Audio.cpp", "int x;");
    WriteText(project / "settings" / "core.json", "{\"wifiPassword\":\"secret\"}");
    WriteText(project / "assets" / "hero.png", "png");
    WriteText(project / "generated" / "build" / "CMakeCache.txt", "CMAKE_GENERATOR:INTERNAL=Ninja");

    const std::vector<ZipEntry> report = CollectProblemReport(project.string());
    std::vector<std::string> names;
    for (const ZipEntry& e : report)
    {
        names.push_back(e.name);
    }
    auto has = [&](const std::string& name) { return std::find(names.begin(), names.end(), name) != names.end(); };
    EXPECT_TRUE(has("system.txt"));
    EXPECT_TRUE(has("project/deki.json"));
    EXPECT_TRUE(has("project/deki-packages.json"));
    EXPECT_TRUE(has("project/packages/deki-audio/package.json"));
    EXPECT_TRUE(has("project/generated/build/CMakeCache.txt"));
    EXPECT_FALSE(has("project/settings/core.json"));
    EXPECT_FALSE(has("project/packages/deki-audio/Audio.cpp"));
    EXPECT_FALSE(has("project/assets/hero.png"));
    for (const ZipEntry& e : report)
    {
        if (e.name.starts_with("project/"))
        {
            EXPECT_EQ(e.data.find("secret"), std::string::npos) << e.name;
        }
    }
}

TEST_F(ProblemReportTest, TheSystemTextNamesTheEditorAndWhatTheProjectFolderHas)
{
    const fs::path project = m_Dir / "my-game";
    WriteText(project / "deki.json", "{}");
    fs::create_directories(project / "generated" / "build");

    const std::string text = DescribeSystem(project.string());
    EXPECT_NE(text.find("Deki Editor "), std::string::npos);
    EXPECT_NE(text.find("git on PATH: "), std::string::npos);
    EXPECT_NE(text.find("Folder: " + project.string()), std::string::npos);
    EXPECT_NE(text.find("generated/build/CMakeCache.txt: missing"), std::string::npos);
    EXPECT_NE(text.find("Longest path: "), std::string::npos);
}

TEST_F(ProblemReportTest, WithNoProjectTheReportSaysSo)
{
    EXPECT_NE(DescribeSystem("").find("No project open."), std::string::npos);
    const std::vector<ZipEntry> report = CollectProblemReport("");
    ASSERT_FALSE(report.empty());
    EXPECT_EQ(report.front().name, "system.txt");
}

TEST_F(ProblemReportTest, SavingPutsADatedZipInTheFolder)
{
    std::string zipPath;
    std::string error;
    ASSERT_TRUE(SaveProblemReport("", m_Dir.string(), zipPath, error)) << error;
    EXPECT_TRUE(fs::exists(zipPath));
    EXPECT_NE(fs::path(zipPath).filename().string().find("deki-problem-report-"), std::string::npos);
    EXPECT_NE(Find(ReadZip(ReadAll(zipPath)), "system.txt"), nullptr);
}

namespace
{

ScrubNames JaneNames()
{
    ScrubNames names;
    names.home = R"(C:\Users\Jane Doe)";
    names.users = { "Jane Doe", "jdoe", "Jane Doe" };
    names.computers = { "JANE-PC", "WORKGROUP-ACME" };
    names.project = R"(D:\Games\Secret Quest)";
    names.projectNames = { "Secret Quest", "Quest of Secrets" };
    return names;
}

void ExpectHidden(const std::string& scrubbed, const std::vector<std::string>& secrets)
{
    for (const std::string& secret : secrets)
    {
        EXPECT_EQ(scrubbed.find(secret), std::string::npos) << "'" << secret << "' is still in:\n" << scrubbed;
    }
}

}  // namespace

TEST(ProblemReportScrub, HidesTheHomeAndProjectFoldersHoweverThePathIsWritten)
{
    const std::string text = R"(log C:\Users\Jane Doe\AppData\Roaming\DekiEditor\Editor.log
cmake c:/users/jane doe/AppData/Local/Temp/ccX.o
yaml "C:\\Users\\Jane Doe\\AppData\\Local\\Temp"
project D:\Games\Secret Quest\generated\build and D:/Games/Secret Quest/assets
escaped "D:\\Games\\Secret Quest\\deki.json"
)";
    const std::string scrubbed = ScrubReportText(text, JaneNames());
    ExpectHidden(scrubbed, { "Jane", "jane", "Secret Quest", "Games" });
    EXPECT_NE(scrubbed.find(R"(<project>\generated\build)"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("<project>/assets"), std::string::npos) << scrubbed;
#ifdef _WIN32
    EXPECT_NE(scrubbed.find(R"(%USERPROFILE%\AppData\Roaming)"), std::string::npos) << scrubbed;
#else
    EXPECT_NE(scrubbed.find(R"(~\AppData\Roaming)"), std::string::npos) << scrubbed;
#endif
}

TEST(ProblemReportScrub, HidesTheNamesOfTheUserTheComputerAndTheProject)
{
    const std::string text = "Opened 'Quest of Secrets' as jdoe on JANE-PC in WORKGROUP-ACME; /c/Users/jdoe/x\n"
                             "jdoe2 and ajdoe are other words\n";
    const std::string scrubbed = ScrubReportText(text, JaneNames());
    ExpectHidden(scrubbed, { "Quest of Secrets", "JANE-PC", "ACME", "/jdoe/", " jdoe " });
    EXPECT_NE(scrubbed.find("'<project name>' as <user> on <computer>"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("jdoe2 and ajdoe"), std::string::npos) << scrubbed;
}

TEST(ProblemReportScrub, LeavesNamesThatAreCommonWords)
{
    ScrubNames names;
    names.users = { "admin", "a" };
    names.projectNames = { "demo", "deki" };
    const std::string text = "admin opened a demo of deki";
    EXPECT_EQ(ScrubReportText(text, names), text);
}

TEST(ProblemReportScrub, HidesTheValuesOfSecretKeys)
{
    const std::string text = R"(password=hunter2
{"token": "abc123def", "wifiPassword": "letmein", "ssid": "HomeNet"}
DEKI_MCP_TOKEN=0123456789abcdef0123
Authorization: Bearer eyabc.def.ghi
api_key: K-998877
enabled: true, Deki::Auth::Login() ran
)";
    const std::string scrubbed = ScrubReportText(text, ScrubNames{});
    ExpectHidden(scrubbed,
                 { "hunter2", "abc123def", "letmein", "HomeNet", "0123456789abcdef0123", "eyabc", "K-998877" });
    EXPECT_NE(scrubbed.find("password=<hidden>"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("enabled: true"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("Deki::Auth::Login()"), std::string::npos) << scrubbed;
}

TEST(ProblemReportScrub, HidesWifiNetworkNames)
{
    const std::string text = "[wifi] connected to 'Casa Garcia 5G'\n[wifi] Connect to \"Office\" failed: timeout\n"
                             "[app] loaded 'scene.json'\n";
    const std::string scrubbed = ScrubReportText(text, ScrubNames{});
    ExpectHidden(scrubbed, { "Casa Garcia", "Office" });
    EXPECT_NE(scrubbed.find("'scene.json'"), std::string::npos) << scrubbed;
}

TEST(ProblemReportScrub, HidesPrivateUrlsButKeepsDekisOwn)
{
    const std::string text = "clone https://bob:pw123@git.acme.internal/team/game.git failed\n"
                             "get https://github.com/someone/private-pkg/archive/main.zip?token=zzz\n"
                             "ssh git@github.com:someone/secret-repo.git\n"
                             "ok https://github.com/dekiengine/deki-2d and http://127.0.0.1:8765/mcp\n"
                             "file:///D:/notes.txt\n";
    const std::string scrubbed = ScrubReportText(text, ScrubNames{});
    ExpectHidden(scrubbed, { "bob", "pw123", "acme", "team/game", "someone", "private-pkg", "secret-repo", "zzz" });
    EXPECT_NE(scrubbed.find("https://<hidden>@<host>/<hidden>"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("https://github.com/<owner>/<repo>/archive/main.zip?<hidden>"), std::string::npos)
        << scrubbed;
    EXPECT_NE(scrubbed.find("git@github.com:<owner>/<repo>"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("https://github.com/dekiengine/deki-2d"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("http://127.0.0.1:8765/mcp"), std::string::npos) << scrubbed;
}

TEST(ProblemReportScrub, HidesEmailsTokensAndAddresses)
{
    const std::string text = "by jane.doe+deki@example.co.uk, git@github.com is fine, deki-audio@0.50.0 too\n"
                             "key ghp_abcdefghijklmnopqrstuvwxyz0123456789 and sk-ant-api03-ABCDEFGHIJKLMNOP\n"
                             "board at 192.168.1.42, mac AA:BB:CC:DD:EE:0F, local 127.0.0.1, version 4.2.0.0\n"
                             "Windows build 10.0.26100.1 at 12:30:45\n";
    const std::string scrubbed = ScrubReportText(text, ScrubNames{});
    ExpectHidden(scrubbed, { "jane.doe", "example.co.uk", "ghp_", "sk-ant", "192.168", "AA:BB" });
    EXPECT_NE(scrubbed.find("by <email>,"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("deki-audio@0.50.0"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("board at <ip>,"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("mac <mac>,"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("127.0.0.1"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("version 4.2.0.0"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("10.0.26100.1 at 12:30:45"), std::string::npos) << scrubbed;
}

TEST_F(ProblemReportTest, NoFileInTheReportHasTheHomeFolderUserOrProject)
{
    const ScrubNames machine = ScrubNamesFor("");
    const fs::path project = m_Dir / "zq-private-quest";
    WriteText(project / "deki.json", "{\"name\": \"Zq Private Quest\"}");
    WriteText(project / "generated" / "build" / "CMakeCache.txt", "CMAKE_HOME_DIRECTORY:INTERNAL=" + project.string() +
                                                                      "\nTEMP=" + machine.home +
                                                                      "\\AppData\\Local\\Temp\n");

    const std::vector<ZipEntry> report = CollectProblemReport(project.string());
    for (const ZipEntry& e : report)
    {
        EXPECT_EQ(e.data.find("zq-private-quest"), std::string::npos) << e.name;
        EXPECT_EQ(e.data.find("Zq Private Quest"), std::string::npos) << e.name;
        if (machine.home.size() >= 4)
        {
            EXPECT_EQ(e.data.find(machine.home), std::string::npos) << e.name;
        }
    }
    const ZipEntry* cache = nullptr;
    for (const ZipEntry& e : report)
    {
        if (e.name == "project/generated/build/CMakeCache.txt")
        {
            cache = &e;
        }
    }
    ASSERT_NE(cache, nullptr);
    EXPECT_NE(cache->data.find("CMAKE_HOME_DIRECTORY:INTERNAL=<project>"), std::string::npos) << cache->data;
}

TEST(ProblemReportScrub, HidesTheOtherProjectsAndTheEditorFolder)
{
    ScrubNames names;
    names.otherProjects = { "D:/deki/apps/smart-home", "D:/deki/apps/smart-home-2" };
    names.otherProjectNames = { "smart-home", "Smart Home" };
    names.editors = { "E:/Tools/Deki Editor 0.60" };
    const std::string text = R"(Opened D:\deki\apps\smart-home-2\deki.json, then D:/deki/apps/smart-home/assets
Project 'Smart Home' saved
cmake E:/Tools/Deki Editor 0.60/toolchain/bin/cmake.exe and "E:\Tools\Deki Editor 0.60\ninja.exe"
CMD_AUTHOR=WARN
)";
    const std::string scrubbed = ScrubReportText(text, names);
    ExpectHidden(scrubbed, { "smart-home", "Smart Home", "Tools", "Deki Editor 0.60" });
    EXPECT_NE(scrubbed.find(R"(<other project>\deki.json)"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("<other project>/assets"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("<editor>/toolchain/bin/cmake.exe"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("CMD_AUTHOR=WARN"), std::string::npos) << scrubbed;
}

TEST(ProblemReportScrub, HidesAPathGluedToACompilerFlag)
{
    ScrubNames names;
    names.editors = { "D:/apps/My Deki" };
    const std::string scrubbed =
        ScrubReportText("g++ -LD:/apps/My Deki/toolchain/lib -ID:/apps/My Deki2/include", names);
    EXPECT_NE(scrubbed.find("-L<editor>/toolchain/lib"), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("-ID:/apps/My Deki2/include"), std::string::npos) << scrubbed;
}

TEST(ProblemReportScrub, HidesAPathAsCMakeAndNinjaRewriteIt)
{
    ScrubNames names;
    names.project = "D:/deki/Γιώργος/game";
    const std::string text = "source: \"D:/deki/\u0393\u03b9\u03ce\u03c1\u03b3\u03bf\u03c2/game/build\"\n"
                             "obj CMakeFiles/x.dir/D_/deki/Γιώργος/game/src/a.cpp.obj\n";
    const std::string scrubbed = ScrubReportText(text, names);
    ExpectHidden(scrubbed, { "\u0393", "Γιώργος", "deki/" });
    EXPECT_NE(scrubbed.find("source: \"<project>/build\""), std::string::npos) << scrubbed;
    EXPECT_NE(scrubbed.find("x.dir/<project>/src/a.cpp.obj"), std::string::npos) << scrubbed;
}
