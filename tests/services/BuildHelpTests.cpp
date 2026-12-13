#include <gtest/gtest.h>

#include "services/BuildHelp.h"

#include <filesystem>
#include <string>

using DekiEditor::BuildHelp;
using DekiEditor::BuildKind;
using DekiEditor::CheckEditorPlace;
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

TEST(BuildHelp, ProjectCodeErrorsNameTheFileTheLineAndTheMessage)
{
    const BuildHelp help =
        ExplainBuildFailure("C:/deki/my-game/src/Hero.cpp:12:5: error: 'speed' was not declared in this scope\n"
                            "ninja: build stopped: subcommand failed.\n",
                            kPlace);
    EXPECT_EQ(help.what, "Your code has an error in Hero.cpp, line 12: 'speed' was not declared in this scope.");
    EXPECT_TRUE(Mentions(help.todo, "save the file"));
    EXPECT_TRUE(help.ownCode);
    EXPECT_TRUE(ExplainBuildFailure("", kPlace).Empty());
    EXPECT_TRUE(ExplainBuildFailure("\r\n  \n", kPlace).Empty());
}

TEST(BuildHelp, SomethingUsedButNeverWrittenIsNamed)
{
    const BuildHelp help =
        ExplainBuildFailure("C:/x/ld.exe: Hero.cpp.obj:Hero.cpp:(.text+0x1f): undefined reference to `Hero::Jump()'\n"
                            "collect2.exe: error: ld returned 1 exit status\n",
                            kPlace);
    EXPECT_EQ(help.what, "The code uses Hero::Jump(), but nothing provides it.");
    EXPECT_TRUE(help.ownCode);
}

TEST(BuildHelp, AFailedSetUpIsNotTheUsersCode)
{
    const BuildHelp help = ExplainBuildFailure(
        "CMake Error at CMakeLists.txt:41 (add_subdirectory):\n  add_subdirectory given source \"x\" which is not "
        "an existing directory.\n-- Configuring incomplete, errors occurred!\n",
        kPlace);
    EXPECT_TRUE(Mentions(help.what, "could not set up this project's build"));
    EXPECT_TRUE(Mentions(help.what, "not an error in your code"));
    EXPECT_TRUE(Mentions(help.todo, "Full Clean"));
    EXPECT_FALSE(help.ownCode);
}

TEST(BuildHelp, AFileOutsideTheProjectIsNotTheUsersCode)
{
    const BuildHelp help = ExplainBuildFailure(
        "C:/deki/editor/deki-engine/src/Scene.cpp:88:3: error: expected ';' before 'return'\n", kPlace);
    EXPECT_TRUE(Mentions(help.what, "Scene.cpp, line 88"));
    EXPECT_TRUE(Mentions(help.what, "not an error in your code"));
    EXPECT_FALSE(help.ownCode);
}

TEST(BuildHelp, AnythingElseStillGetsASentence)
{
    const BuildHelp help = ExplainBuildFailure("ninja: build stopped: subcommand failed.\n", kPlace);
    EXPECT_TRUE(Mentions(help.what, "does not recognise"));
    EXPECT_TRUE(Mentions(help.todo, "Save a Problem Report"));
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
    EXPECT_TRUE(Mentions(help.todo, "Package Manager"));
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

TEST(BuildHelp, ADeviceBuildGetsItsOwnAdvice)
{
    BuildPlace device = kPlace;
    device.kind = BuildKind::Device;
    const BuildHelp tooBig = ExplainBuildFailure(
        "ld: region `iram0_0_seg' overflowed by 1234 bytes\ncollect2: error: ld returned 1 exit status\n", device);
    EXPECT_TRUE(Mentions(tooBig.what, "too big for this board"));
    EXPECT_FALSE(tooBig.ownCode);

    const BuildHelp tools = ExplainBuildFailure(
        "'idf.py' is not recognized as an internal or external command,\noperable program or batch file.\n", device);
    EXPECT_TRUE(Mentions(tools.what, "build tool this board needs"));
    EXPECT_TRUE(Mentions(tools.todo, "Build panel"));

    const BuildHelp code = ExplainBuildFailure("C:/deki/my-game/src/Hero.cpp:12:5: error: expected ';'\n", device);
    EXPECT_TRUE(code.ownCode);
    EXPECT_EQ(code.todo, "Fix it, then build again.");

    const BuildHelp setUp = ExplainBuildFailure("CMake Error at CMakeLists.txt:3 (project):\n  broken\n", device);
    EXPECT_TRUE(Mentions(setUp.todo, "Clean button in the Build panel"));
}

TEST(BuildHelp, AFailedDeploySaysWhatTheBoardDid)
{
    BuildPlace deploy = kPlace;
    deploy.kind = BuildKind::Deploy;
    EXPECT_TRUE(Mentions(ExplainBuildFailure("A fatal error occurred: Failed to connect to ESP32-S3: No serial "
                                             "data received.\n",
                                             deploy)
                             .what,
                         "did not answer"));
    EXPECT_TRUE(Mentions(
        ExplainBuildFailure("could not open port 'COM5': PermissionError(13, 'Access is denied.')\n", deploy).what,
        "in use by another program"));
    EXPECT_TRUE(Mentions(ExplainBuildFailure("exit code 2\n", deploy).what, "could not be sent or started"));
    EXPECT_TRUE(ExplainBuildFailure("\n", deploy).Empty());
}

TEST(BuildHelp, ADeviceBuildIsStoppedOnlyWhereItsToolsCannotRead)
{
    using DekiEditor::CheckDevicePlace;
    using DekiEditor::FitsSystemCodePage;
    const std::string greek = "C:/Users/" + Utf8(u8"Γιώργος") + "/game";

    EXPECT_TRUE(CheckDevicePlace("C:/deki/game", "ESP-IDF", false).Empty());
    EXPECT_TRUE(CheckDevicePlace(greek, "Native (Desktop)", true).Empty());

    // What a Greek name does depends on the system's own language.
    const DekiEditor::BuildHelp help = CheckDevicePlace(greek, "ESP-IDF", false);
    EXPECT_EQ(help.Empty(), FitsSystemCodePage(greek));
    if (!help.Empty())
    {
        EXPECT_NE(help.what.find("ESP-IDF cannot build from this folder"), std::string::npos);
        EXPECT_NE(help.todo.find("not of Deki"), std::string::npos);
    }

    // A user name in another language: the tools' own folder is named,
    // and the project's folder does not matter.
    const std::string home = "C:/Users/" + Utf8(u8"Γιώργος") + "/.deki-editor/toolchains";
    const DekiEditor::BuildHelp tools = CheckDevicePlace("C:/deki/game", "ESP-IDF", false, { home });
    EXPECT_EQ(tools.Empty(), FitsSystemCodePage(home));
    if (!tools.Empty())
    {
        EXPECT_NE(tools.what.find("cannot build on this computer"), std::string::npos);
        EXPECT_NE(tools.what.find(".deki-editor"), std::string::npos);
    }
    EXPECT_TRUE(CheckDevicePlace("C:/deki/game", "Web", true, { home }).Empty());
}

TEST(BuildHelp, ALongBuildPathIsWarnedAboutOnlyWhenWindowsWouldStopIt)
{
    using DekiEditor::CheckDevicePathLength;
    const std::string project = "C:/Users/someone/Documents/Deki/projects/my-game";

    EXPECT_TRUE(CheckDevicePathLength(project, "ESP-IDF", 200, false).Empty());
    EXPECT_TRUE(CheckDevicePathLength(project, "ESP-IDF", 300, true).Empty());
#ifdef _WIN32
    const DekiEditor::BuildHelp help = CheckDevicePathLength(project, "ESP-IDF", 300, false);
    ASSERT_FALSE(help.Empty());
    EXPECT_NE(help.what.find("ESP-IDF may not build from this folder"), std::string::npos);
    EXPECT_NE(help.what.find("300"), std::string::npos);
    EXPECT_NE(help.todo.find("long paths"), std::string::npos);
#endif
}

TEST(BuildHelp, TheEditorsFolderIsCheckedOnItsOwn)
{
    BuildPlace zip;
    zip.editorDir = "C:\\Users\\jane\\AppData\\Local\\Temp\\Temp1_DekiEditor.zip\\DekiEditor";
    const std::vector<BuildHelp> found = CheckEditorPlace(zip);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_TRUE(Mentions(found[0].what, "temporary folder"));
    EXPECT_TRUE(Mentions(found[0].todo, "Extract the whole ZIP"));

    BuildPlace fine;
    fine.editorDir = "C:/deki/editor";
    EXPECT_TRUE(CheckEditorPlace(fine).empty());
}

TEST(BuildHelp, TheShownLineFallsBackToEnglish)
{
    EXPECT_EQ((BuildHelp{ "What.", "Do this." }).ShownLine(), "What. Do this.");
    const BuildHelp made = ExplainBuildFailure("[BUILD TIMEOUT: process killed]", kPlace);
    EXPECT_FALSE(made.whatShown.empty());
    EXPECT_FALSE(made.ShownLine().empty());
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

    // Japanese letters on a Japanese Windows fit, but those whose second
    // byte is the one of \ (表, ソ) still break a path.
    EXPECT_TRUE(FitsCodePage("C:/" + Utf8(u8"ゲーム") + "/" + Utf8(u8"日本"), 932));
    EXPECT_FALSE(FitsCodePage("C:/" + Utf8(u8"表示"), 932));
    EXPECT_FALSE(FitsCodePage("C:/" + Utf8(u8"ソフト"), 932));
    EXPECT_TRUE(FitsCodePage("C:/" + Utf8(u8"表示"), 65001));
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
