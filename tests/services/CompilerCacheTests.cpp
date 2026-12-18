// The compiler cache every project build goes through: the CMake the editor
// writes for it (CMakeGen::EmitCompilerCache), the check for the date and time
// macros a cached file would answer wrongly, and what the engine's
// cmake/DekiCompilerCache.cmake makes of it.

#include <gtest/gtest.h>

#include <deki-editor/build/CMakeGenUtils.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace DekiEditor;
namespace fs = std::filesystem;

namespace
{

// A project folder with nothing in it, removed again at the end of the test.
struct TempProject
{
    fs::path root;

    explicit TempProject(const char* name)
        : root(fs::temp_directory_path() / name)
    {
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root);
    }
    ~TempProject()
    {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    void Write(const std::string& relative, const std::string& text) const
    {
        const fs::path file = root / relative;
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
};

// What deki_compiler_cache leaves in the caller's scope, run as a script with
// a stand-in ccache.exe in the editor's folder. before goes ahead of the call.
struct CacheResult
{
    std::string launcher;
    std::string cxxLauncher;
    std::string cLauncher;
    bool ran = false;
};

CacheResult RunCompilerCache(const std::string& arguments, const std::string& before = "", bool withCcache = true)
{
    const fs::path dir = fs::temp_directory_path() / "deki compiler cache";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "editor");
    if (withCcache)
    {
        std::ofstream(dir / "editor" / "ccache.exe", std::ios::binary) << "MZ";
#ifndef _WIN32
        std::ofstream(dir / "editor" / "ccache", std::ios::binary) << "#!/bin/sh\n";
        fs::permissions(dir / "editor" / "ccache", fs::perms::owner_all, ec);
#endif
    }
    const std::string at = dir.generic_string();
    // Nothing else on PATH is found: the answer depends on the folder above only.
    std::ofstream(dir / "run.cmake") << "set(ENV{PATH} \"\")\n"
                                     << "set(CMAKE_PROGRAM_PATH \"\")\n"
                                     << "set(CMAKE_SYSTEM_PROGRAM_PATH \"\")\n"
                                     << "set(DEKI_EDITOR_DIR \"" << at << "/editor\")\n"
                                     << before << "include(\"" DEKI_COMPILER_CACHE_SCRIPT "\")\n"
                                     << "deki_compiler_cache(" << arguments << ")\n"
                                     << "file(WRITE \"" << at << "/launcher.txt\" \"${DEKI_COMPILER_CACHE}\")\n"
                                     << "file(WRITE \"" << at << "/cxx.txt\" \"${CMAKE_CXX_COMPILER_LAUNCHER}\")\n"
                                     << "file(WRITE \"" << at << "/c.txt\" \"${CMAKE_C_COMPILER_LAUNCHER}\")\n";
    std::string command = "\"" DEKI_TEST_CMAKE "\" -P \"" + at + "/run.cmake\"";
#ifdef _WIN32
    // cmd takes the outermost quotes away.
    command = "\"" + command + "\"";
#endif
    CacheResult result;
    if (std::system(command.c_str()) == 0)
    {
        auto read = [&](const char* name)
        {
            std::ifstream in(dir / name, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        };
        result.launcher = read("launcher.txt");
        result.cxxLauncher = read("cxx.txt");
        result.cLauncher = read("c.txt");
        result.ran = true;
    }
    fs::remove_all(dir, ec);
    return result;
}

bool Has(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST(CompilerCache, ProjectWithoutTimeMacrosDoesNotNameTheBuildTime)
{
    TempProject project("deki cache plain project");
    project.Write("src/Game.cpp", "int Answer() { return 42; }\n");
    project.Write("packages/deki-2d/Sprite.h", "#pragma once\nstruct Sprite {};\n");
    EXPECT_FALSE(CMakeGen::NamesTheBuildTime(project.root.string()));
}

TEST(CompilerCache, TimeMacrosInTheGameOrAPackageAreFound)
{
    for (const char* place : { "src/Version.cpp", "packages/deki-net/Banner.h", "src/deep/er/Stamp.inl" })
    {
        TempProject project("deki cache time project");
        project.Write(place, "const char* built = __DATE__ \" \" __TIME__;\n");
        EXPECT_TRUE(CMakeGen::NamesTheBuildTime(project.root.string())) << place;
    }
    TempProject project("deki cache timestamp project");
    project.Write("src/Log.c", "const char* t = __TIMESTAMP__;\n");
    EXPECT_TRUE(CMakeGen::NamesTheBuildTime(project.root.string()));
}

TEST(CompilerCache, EditorAndTestsFoldersAreNotPartOfABuild)
{
    TempProject project("deki cache editor project");
    project.Write("packages/deki-net/editor/About.cpp", "const char* d = __DATE__;\n");
    project.Write("packages/deki-net/tests/When.cpp", "const char* t = __TIME__;\n");
    project.Write("packages/deki-net/notes.txt", "__DATE__ in a text file\n");
    EXPECT_FALSE(CMakeGen::NamesTheBuildTime(project.root.string()));
}

TEST(CompilerCache, WrittenSetupCallsTheEngineModuleForTheProject)
{
    TempProject project("deki cache emit project");
    std::ostringstream out;
    CMakeGen::EmitCompilerCache(out, project.root.string());
    const std::string s = out.str();
    // OPTIONAL: an engine older than the module builds without the cache.
    EXPECT_TRUE(Has(s, "include(\"${DEKI_ENGINE_PATH}/cmake/DekiCompilerCache.cmake\" OPTIONAL")) << s;
    EXPECT_TRUE(Has(s, "deki_compiler_cache(\"${DEKI_PROJECT_ROOT}\")")) << s;
    EXPECT_LT(s.find("include("), s.find("deki_compiler_cache("));
}

TEST(CompilerCache, WrittenSetupPassesTimeMacrosAndCodegenOnly)
{
    TempProject project("deki cache emit time project");
    project.Write("src/Version.cpp", "const char* built = __TIME__;\n");
    std::ostringstream out;
    CMakeGen::EmitCompilerCache(out, project.root.string(), true);
    EXPECT_TRUE(Has(out.str(), "deki_compiler_cache(\"${DEKI_PROJECT_ROOT}\" TIME_MACROS_USED CODEGEN_ONLY)"))
        << out.str();
}

TEST(CompilerCache, ModuleSendsEveryCompileThroughCcache)
{
    const CacheResult r = RunCompilerCache("\"D:/Games/My Game\"");
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(Has(r.cxxLauncher, "/editor/ccache.exe") || Has(r.cxxLauncher, "/editor/ccache")) << r.cxxLauncher;
    // The project's paths count as relative ones, and the folder the compiler
    // ran in does not count, so another project finds the same entries.
    EXPECT_TRUE(Has(r.cxxLauncher, "base_dir=D:/Games/My Game")) << r.cxxLauncher;
    EXPECT_TRUE(Has(r.cxxLauncher, "hash_dir=false")) << r.cxxLauncher;
    // No second preprocessor pass, which a precompiled header would not survive.
    EXPECT_TRUE(Has(r.cxxLauncher, "depend_mode=true")) << r.cxxLauncher;
    EXPECT_TRUE(Has(r.cxxLauncher, "absolute_paths_in_stderr=true")) << r.cxxLauncher;
    EXPECT_TRUE(Has(r.cxxLauncher, "sloppiness=pch_defines,time_macros")) << r.cxxLauncher;
    EXPECT_EQ(r.cLauncher, r.cxxLauncher);
}

TEST(CompilerCache, GeneratorKeepsFullPathsInItsHeaderList)
{
    // The generator's check reads the headers its compile listed. With a
    // base_dir ccache writes them as relative paths, which that check cannot
    // find, and every unit was made again on every build.
    const CacheResult r = RunCompilerCache("\"D:/Games/My Game\"");
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(Has(r.launcher, "ccache")) << r.launcher;
    // Empty, so one from the environment (an ESP-IDF build sets it) is not used.
    EXPECT_TRUE(Has(r.launcher, "base_dir=;")) << r.launcher;
    EXPECT_FALSE(Has(r.launcher, "base_dir=D:")) << r.launcher;
    EXPECT_TRUE(Has(r.launcher, "depend_mode=true")) << r.launcher;
    EXPECT_TRUE(Has(r.launcher, "sloppiness=pch_defines,time_macros")) << r.launcher;
}

TEST(CompilerCache, TimeMacrosKeepTheirSloppinessOff)
{
    const CacheResult r = RunCompilerCache("\"D:/p\" TIME_MACROS_USED");
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(Has(r.cxxLauncher, "sloppiness=pch_defines")) << r.cxxLauncher;
    EXPECT_FALSE(Has(r.cxxLauncher, "time_macros")) << r.cxxLauncher;
    EXPECT_FALSE(Has(r.launcher, "time_macros")) << r.launcher;
}

TEST(CompilerCache, CodegenOnlyLeavesTheBuildsOwnCompilesAlone)
{
    const CacheResult r = RunCompilerCache("\"D:/p\" CODEGEN_ONLY");
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(Has(r.launcher, "ccache")) << r.launcher;
    EXPECT_TRUE(r.cxxLauncher.empty()) << r.cxxLauncher;
    EXPECT_TRUE(r.cLauncher.empty()) << r.cLauncher;
}

TEST(CompilerCache, MsvcBuildsKeepTheirCompilesAndCacheOnlyTheGenerator)
{
    const CacheResult r = RunCompilerCache("\"D:/p\"", "set(MSVC 1)\n");
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(Has(r.launcher, "ccache")) << r.launcher;
    EXPECT_TRUE(r.cxxLauncher.empty()) << r.cxxLauncher;
    EXPECT_TRUE(r.cLauncher.empty()) << r.cLauncher;
}

TEST(CompilerCache, ALauncherTheBuildWasGivenWins)
{
    const CacheResult r = RunCompilerCache("\"D:/p\"", "set(CMAKE_CXX_COMPILER_LAUNCHER my-launcher)\n");
    ASSERT_TRUE(r.ran);
    EXPECT_EQ(r.cxxLauncher, "my-launcher");
    EXPECT_TRUE(r.launcher.empty()) << r.launcher;
}

TEST(CompilerCache, CanBeTurnedOff)
{
    const CacheResult r = RunCompilerCache("\"D:/p\"", "set(DEKI_NO_COMPILER_CACHE ON)\n");
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(r.launcher.empty()) << r.launcher;
    EXPECT_TRUE(r.cxxLauncher.empty()) << r.cxxLauncher;
}

TEST(CompilerCache, WithoutCcacheTheBuildCompilesAsBefore)
{
    const CacheResult r = RunCompilerCache("\"D:/p\"", "", false);
    ASSERT_TRUE(r.ran);
    EXPECT_TRUE(r.launcher.empty()) << r.launcher;
    EXPECT_TRUE(r.cxxLauncher.empty()) << r.cxxLauncher;
    EXPECT_TRUE(r.cLauncher.empty()) << r.cLauncher;
}
