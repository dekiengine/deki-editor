#include <gtest/gtest.h>

#include "services/hot_reload/BuildRecovery.h"

#include <filesystem>
#include <fstream>
#include <string>

using DekiEditor::CMakeCacheMissingTool;
using DekiEditor::CompileFailureRecovery;
using DekiEditor::CompileRecovery;
using DekiEditor::IsStaleCacheConfigureError;
namespace fs = std::filesystem;

namespace
{

class BuildRecoveryTest : public ::testing::Test
{
protected:
    fs::path dir;

    void SetUp() override
    {
        dir = fs::temp_directory_path() / "deki_build_recovery_test";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "build");
        fs::create_directories(dir / "tools");
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    std::string Tool(const std::string& name)
    {
        const fs::path path = dir / "tools" / name;
        std::ofstream(path) << "tool";
        return path.generic_string();
    }

    void WriteCache(const std::string& text)
    {
        std::ofstream(dir / "build" / "CMakeCache.txt", std::ios::binary) << text;
    }

    std::string BuildDir() const { return (dir / "build").string(); }
};

}  // namespace

TEST(BuildRecovery, NoCacheIsWipedAndConfigured)
{
    EXPECT_EQ(CompileFailureRecovery("Error: not a CMake build directory (missing CMakeCache.txt)", false),
              CompileRecovery::WipeAndReconfigure);
    EXPECT_EQ(CompileFailureRecovery("Error: not a CMake build directory (missing CMakeCache.txt)", true),
              CompileRecovery::WipeAndReconfigure);
    EXPECT_EQ(CompileFailureRecovery("Error: could not find CMAKE_GENERATOR in Cache", true),
              CompileRecovery::WipeAndReconfigure);
    EXPECT_EQ(CompileFailureRecovery("Error: D:/p/generated/build is not a directory", false),
              CompileRecovery::WipeAndReconfigure);
}

TEST(BuildRecovery, FailedCMakeRerunIsConfiguredInPlace)
{
    const std::string output = "FAILED: CMakeFiles/cmake.verify_globs\n"
                               "ninja: error: rebuilding 'build.ninja': subcommand failed\n";
    EXPECT_EQ(CompileFailureRecovery(output, true), CompileRecovery::Reconfigure);
}

TEST(BuildRecovery, CodeErrorsAreReported)
{
    const std::string output = "OggDecode.cpp:13:10: fatal error: stb_vorbis.c: No such file or directory\n"
                               "ninja: build stopped: subcommand failed.\n";
    EXPECT_EQ(CompileFailureRecovery(output, true), CompileRecovery::None);
    EXPECT_EQ(CompileFailureRecovery("", true), CompileRecovery::None);
}

TEST(BuildRecovery, StaleCacheConfigureErrors)
{
    EXPECT_TRUE(IsStaleCacheConfigureError("  The CMAKE_CXX_COMPILER:\n\n"
                                           "    D:/old/DekiEditor/toolchain/mingw64/bin/g++.exe\n\n"
                                           "  is not a full path to an existing compiler tool."));
    EXPECT_TRUE(IsStaleCacheConfigureError("You have changed variables that require your cache to be deleted."));
    EXPECT_TRUE(IsStaleCacheConfigureError("Error: generator : Ninja\n"
                                           "Does not match the generator used previously: MinGW Makefiles\n"
                                           "Either remove the CMakeCache.txt file and CMakeFiles directory or "
                                           "choose a different binary directory."));
    EXPECT_TRUE(IsStaleCacheConfigureError("CMake Error: CMake was unable to find a build program corresponding "
                                           "to \"Ninja\".  CMAKE_MAKE_PROGRAM is not set."));
    EXPECT_TRUE(IsStaleCacheConfigureError("DEKI_ENGINE_PATH and DEKI_EDITOR_DIR must be supplied"));
    EXPECT_FALSE(IsStaleCacheConfigureError("CMake Error at CMakeLists.txt:40 (add_library):\n"
                                            "  Cannot find source file:\n\n    src/Missing.cpp"));
}

TEST_F(BuildRecoveryTest, NoMissingToolWithoutCache)
{
    EXPECT_EQ(CMakeCacheMissingTool(BuildDir()), "");
}

TEST_F(BuildRecoveryTest, NoMissingToolWhenAllExist)
{
    WriteCache("CMAKE_COMMAND:INTERNAL=" + Tool("cmake.exe") + "\n" + "CMAKE_MAKE_PROGRAM:FILEPATH=" +
               Tool("ninja.exe") + "\r\n" + "CMAKE_CXX_COMPILER:FILEPATH=" + Tool("g++.exe") + "\n" +
               "CMAKE_C_COMPILER:FILEPATH=" + Tool("gcc.exe") + "\n");
    EXPECT_EQ(CMakeCacheMissingTool(BuildDir()), "");
}

TEST_F(BuildRecoveryTest, MovedEditorLeavesMissingTools)
{
    const std::string gone = (dir / "old-editor" / "toolchain" / "cmake.exe").generic_string();
    WriteCache("CMAKE_COMMAND:INTERNAL=" + gone + "\n" + "CMAKE_CXX_COMPILER:FILEPATH=" + Tool("g++.exe") + "\n");
    EXPECT_EQ(CMakeCacheMissingTool(BuildDir()), "CMAKE_COMMAND (" + gone + ")");
}

TEST_F(BuildRecoveryTest, MissingCompilerIsFound)
{
    const std::string gone = (dir / "old-editor" / "g++.exe").generic_string();
    WriteCache("CMAKE_COMMAND:INTERNAL=" + Tool("cmake.exe") + "\n" + "CMAKE_CXX_COMPILER:FILEPATH=" + gone + "\n");
    EXPECT_EQ(CMakeCacheMissingTool(BuildDir()), "CMAKE_CXX_COMPILER (" + gone + ")");
}

TEST_F(BuildRecoveryTest, BareToolNamesAreNotChecked)
{
    WriteCache("CMAKE_CXX_COMPILER:FILEPATH=g++\nCMAKE_MAKE_PROGRAM:FILEPATH=ninja\n");
    EXPECT_EQ(CMakeCacheMissingTool(BuildDir()), "");
}

TEST_F(BuildRecoveryTest, NonEnglishToolPathIsReadAsUtf8)
{
    const fs::path folder = dir / fs::path(u8"Γιώργος");
    fs::create_directories(folder);
    const fs::path tool = folder / "g++.exe";
    std::ofstream(tool) << "tool";
    const std::u8string utf8 = tool.generic_u8string();
    WriteCache("CMAKE_CXX_COMPILER:FILEPATH=" + std::string(utf8.begin(), utf8.end()) + "\n");
    EXPECT_EQ(CMakeCacheMissingTool(BuildDir()), "");
}
