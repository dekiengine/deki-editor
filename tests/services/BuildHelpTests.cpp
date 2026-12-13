#include <gtest/gtest.h>

#include "services/BuildHelp.h"

#include <filesystem>
#include <string>

using DekiEditor::BuildHelp;
using DekiEditor::BuildPlace;
using DekiEditor::CheckBuildPlace;
using DekiEditor::ExplainBuildFailure;
using DekiEditor::FitsCodePage;
using DekiEditor::IsTemporaryFolder;
namespace fs = std::filesystem;

namespace
{

std::string Utf8(const char8_t* text)
{
    const std::u8string value(text);
    return std::string(value.begin(), value.end());
}

const BuildPlace kPlace{ "C:/deki/my-game", "C:/deki/editor" };

bool Mentions(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST(BuildHelp, ProjectCodeErrorsNeedNoExplanation)
{
    const BuildHelp help =
        ExplainBuildFailure("C:/deki/my-game/src/Hero.cpp:12:5: error: 'speed' was not declared in this scope\n"
                            "ninja: build stopped: subcommand failed.\n",
                            kPlace);
    EXPECT_TRUE(help.Empty());
    EXPECT_TRUE(ExplainBuildFailure("", kPlace).Empty());
}

TEST(BuildHelp, PackageMissingAFileNamesThePackageAndTheFile)
{
    const BuildHelp help = ExplainBuildFailure(
        "C:/deki/my-game/packages/deki-audio/editor/OggDecode.cpp:13:10: fatal error: stb_vorbis.c: No such file "
        "or directory\n",
        kPlace);
    EXPECT_TRUE(Mentions(help.what, "deki-audio"));
    EXPECT_TRUE(Mentions(help.what, "stb_vorbis.c"));
    EXPECT_TRUE(Mentions(help.todo, "Update"));
    EXPECT_TRUE(Mentions(help.todo, "Save a Problem Report"));
}

TEST(BuildHelp, PackageThatDoesNotCompileIsAVersionMismatch)
{
    const BuildHelp help =
        ExplainBuildFailure("D:\\deki\\my-game\\packages\\deki-3d\\editor\\MeshShaderUse.cpp:973:9: error: 'struct "
                            "DekiRendering::ShaderUse' has no member named 'defines'\n",
                            kPlace);
    EXPECT_TRUE(Mentions(help.what, "deki-3d"));
    EXPECT_TRUE(Mentions(help.what, "does not build with this version"));
}

TEST(BuildHelp, MissingIncludeInProjectCodePointsAtPackages)
{
    const BuildHelp help = ExplainBuildFailure(
        "C:/deki/my-game/src/demos/GpsDemo.h:6:10: fatal error: TextComponent.h: No such file or directory\n", kPlace);
    EXPECT_TRUE(Mentions(help.what, "TextComponent.h"));
    EXPECT_TRUE(Mentions(help.todo, "Packages window"));
}

TEST(BuildHelp, MachineProblemsComeBeforeCodeErrors)
{
    const std::string code = "C:/deki/my-game/src/Hero.cpp:12:5: error: something\n";
    EXPECT_TRUE(Mentions(ExplainBuildFailure(code + "\n[BUILD TIMEOUT: process killed]\n", kPlace).what, "too long"));
    EXPECT_TRUE(Mentions(ExplainBuildFailure("ld.exe: final link failed: No space left on device", kPlace).what,
                         "disk is full"));
    EXPECT_TRUE(Mentions(ExplainBuildFailure("cc1plus.exe: out of memory allocating 65536 bytes", kPlace).what,
                         "ran out of memory"));
    EXPECT_TRUE(
        Mentions(ExplainBuildFailure("ld.exe: cannot open output file bin/game.dll: Permission denied", kPlace).what,
                 "could not be written"));
    EXPECT_TRUE(Mentions(ExplainBuildFailure("fatal: unable to access 'https://github.com/x/y/': Could not "
                                             "resolve host: github.com",
                                             kPlace)
                             .what,
                         "internet"));
}

TEST(BuildHelp, BrokenToolsAndBuildFolder)
{
    EXPECT_TRUE(Mentions(ExplainBuildFailure("  The CMAKE_CXX_COMPILER:\n    C:/old/g++.exe\n  is not a full path "
                                             "to an existing compiler tool.",
                                             kPlace)
                             .what,
                         "build tools are missing"));
    const BuildHelp folder = ExplainBuildFailure("Error: not a CMake build directory (missing CMakeCache.txt)", kPlace);
    EXPECT_TRUE(Mentions(folder.what, "build folder is damaged"));
    EXPECT_TRUE(Mentions(folder.todo, "Full Clean"));
    EXPECT_TRUE(Mentions(ExplainBuildFailure("ninja: error: rebuilding 'build.ninja': subcommand failed", kPlace).what,
                         "build folder is damaged"));
}

TEST(BuildHelp, LineJoinsBothSentences)
{
    EXPECT_EQ((BuildHelp{ "What.", "Do this." }).Line(), "What. Do this.");
    EXPECT_EQ((BuildHelp{ "What.", "" }).Line(), "What.");
}

TEST(BuildHelp, TemporaryFolders)
{
    EXPECT_TRUE(IsTemporaryFolder("C:\\Users\\jane\\AppData\\Local\\Temp\\Temp1_DekiEditor.zip\\DekiEditor"));
    EXPECT_TRUE(IsTemporaryFolder("c:/users/jane/appdata/local/temp"));
    EXPECT_TRUE(IsTemporaryFolder((fs::temp_directory_path() / "deki-project").string()));
    EXPECT_FALSE(IsTemporaryFolder("C:\\deki\\my-game"));
    EXPECT_FALSE(IsTemporaryFolder(""));
}

#ifdef _WIN32
TEST(BuildHelp, LettersOutsideTheCodePage)
{
    const std::string greek = "C:/Users/" + Utf8(u8"Γιώργος") + "/deki-demo";
    EXPECT_TRUE(FitsCodePage("C:/deki/my game", 1252));
    EXPECT_FALSE(FitsCodePage(greek, 1252));
    EXPECT_TRUE(FitsCodePage(greek, 1253));
    EXPECT_TRUE(FitsCodePage(greek, 65001));
    EXPECT_TRUE(FitsCodePage("C:/Users/" + Utf8(u8"José") + "/game", 1252));
    EXPECT_FALSE(FitsCodePage("C:/" + Utf8(u8"ゲーム"), 1252));
}

TEST(BuildHelp, AnyLanguageIsFineWhenTheToolsReadIt)
{
    const std::string greek = "C:/" + Utf8(u8"Γιώργος") + "/" + Utf8(u8"ゲーム");
    const BuildPlace place{ greek + "/my-game", greek + "/editor", true };
    EXPECT_TRUE(CheckBuildPlace(place).empty());
    EXPECT_TRUE(ExplainBuildFailure("collect2.exe: error: ld returned 1 exit status", place).what.find("letters") ==
                std::string::npos);
}

TEST(BuildHelp, AMissingLinkerIsNotTakenToReadAnyPath)
{
#ifdef _WIN32
    EXPECT_FALSE(DekiEditor::ToolsReadAnyPath("C:/deki/no-such-folder/ld.exe"));
#else
    EXPECT_TRUE(DekiEditor::ToolsReadAnyPath("ld"));
#endif
}

TEST(BuildHelp, DeepProjectFolderIsReported)
{
    const BuildPlace place{ "C:/" + std::string(150, 'a') + "/my-game", "C:/deki/editor" };
    const std::vector<BuildHelp> found = CheckBuildPlace(place);
    ASSERT_FALSE(found.empty());
    EXPECT_TRUE(Mentions(found.front().what, "too deep"));
    EXPECT_TRUE(Mentions(found.front().todo, "C:\\deki\\my-game"));
}
#endif

TEST(BuildHelp, EditorStartedFromInsideTheZip)
{
    const BuildPlace place{ "", "C:/Users/jane/AppData/Local/Temp/Temp1_DekiEditor.zip/DekiEditor" };
    const std::vector<BuildHelp> found = CheckBuildPlace(place);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_TRUE(Mentions(found.front().what, "temporary folder"));
    EXPECT_TRUE(Mentions(found.front().todo, "Extract the whole ZIP"));
}

TEST(BuildHelp, AnOrdinaryPlaceIsFine)
{
    EXPECT_TRUE(CheckBuildPlace({ "C:/deki/no-such-project", "C:/deki/editor" }).empty());
}
