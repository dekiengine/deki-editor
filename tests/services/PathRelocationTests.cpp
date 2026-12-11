// Following folders that were moved after absolute paths into them were
// written down: the editor's own CMake cache after its checkout moves, and the
// comparisons that decide a build tree belongs somewhere else.

#include <gtest/gtest.h>

#include <deki-editor/CMakeCacheReader.h>
#include <deki-editor/PathRelocation.h>

#include <filesystem>
#include <fstream>
#include <string>

using DekiEditor::IsSameOrInside;
using DekiEditor::ReadCMakeCachePath;
using DekiEditor::RelocateRecordedPath;
using DekiEditor::SamePath;
namespace fs = std::filesystem;

namespace
{

struct TempRoot
{
    fs::path dir;
    TempRoot()
    {
        dir = fs::temp_directory_path() / "deki_path_relocation_test";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir);
    }
    ~TempRoot()
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

std::string Generic(const fs::path& path)
{
    return path.lexically_normal().generic_string();
}

}  // namespace

TEST(PathRelocation, SamePathIgnoresSpellingButNotPlace)
{
    const fs::path base = fs::temp_directory_path() / "deki_same_path";
    EXPECT_TRUE(SamePath(base / "a" / "b", base / "a" / "c" / ".." / "b" / ""));
    EXPECT_FALSE(SamePath(base / "a" / "b", base / "a" / "b2"));
    EXPECT_FALSE(SamePath("", ""));
    EXPECT_FALSE(SamePath(base, ""));
}

#ifdef _WIN32
// CMake writes the drive letter of CMAKE_CACHEFILE_DIR in lower case.
TEST(PathRelocation, SamePathOnWindowsIgnoresCaseAndSeparators)
{
    EXPECT_TRUE(SamePath("C:\\Dkt\\Home-50\\generated\\build", "c:/dkt/home-50/generated/build/"));
}
#endif

TEST(PathRelocation, InsideMeansWholeFolderNames)
{
    const fs::path build = fs::temp_directory_path() / "deki_inside" / "build";
    EXPECT_TRUE(IsSameOrInside(build, build));
    EXPECT_TRUE(IsSameOrInside(build / "bin" / "DekiEditor.exe", build));
    EXPECT_FALSE(IsSameOrInside(build.parent_path() / "build-old" / "bin", build));
    EXPECT_FALSE(IsSameOrInside(build.parent_path(), build));
}

// The editor's SDL3 lives in its build folder, so it moves with it whether it
// exists yet or not.
TEST(PathRelocation, APathInsideTheMovedFolderMovesWithIt)
{
    TempRoot t;
    const fs::path recorded = t.dir / "old" / "deki" / "deki-editor" / "build";
    const fs::path actual = t.dir / "new" / "deki-editor" / "build";
    EXPECT_EQ(Generic(RelocateRecordedPath(recorded / "_deps" / "sdl3-src" / "include", recorded, actual)),
              Generic(actual / "_deps" / "sdl3-src" / "include"));
}

// The whole checkout moved: a neighbour of the build folder that is gone is
// found at the same place beside the new one.
TEST(PathRelocation, AGoneNeighbourFollowsTheCheckout)
{
    TempRoot t;
    const fs::path recorded = t.dir / "old" / "work" / "deki" / "deki-editor" / "build";
    const fs::path actual = t.dir / "new" / "deki" / "deki-editor" / "build";
    fs::create_directories(t.dir / "new" / "deki" / "packages");

    EXPECT_EQ(Generic(RelocateRecordedPath(t.dir / "old" / "work" / "deki" / "packages", recorded, actual)),
              Generic(t.dir / "new" / "deki" / "packages"));
}

// C:/dkt/x moving to D:/dkt/x says nothing about a compiler in C:/msys64.
TEST(PathRelocation, AnOutsidePathThatStillExistsIsKept)
{
    TempRoot t;
    const fs::path tools = t.dir / "old" / "tools";
    fs::create_directories(tools);
    fs::create_directories(t.dir / "new" / "tools");
    const fs::path recorded = t.dir / "old" / "project" / "build";
    const fs::path actual = t.dir / "new" / "project" / "build";

    EXPECT_EQ(RelocateRecordedPath(tools, recorded, actual), tools);
}

TEST(PathRelocation, AGonePathWithNowhereToGoIsKept)
{
    TempRoot t;
    const fs::path gone = t.dir / "old" / "nothing-here";
    EXPECT_EQ(RelocateRecordedPath(gone, t.dir / "old" / "build", t.dir / "new" / "build"), gone);
}

TEST(PathRelocation, NothingMovesWhenTheFolderIsWhereItWas)
{
    TempRoot t;
    const fs::path build = t.dir / "build";
    const fs::path inside = build / "_deps";
    EXPECT_EQ(RelocateRecordedPath(inside, build, build), inside);
}

// The editor reads SDL3's folders out of its own cache for every package
// build. After the checkout moved they must come back at the new place.
TEST(PathRelocation, ACachePathFollowsItsMovedBuildFolder)
{
    TempRoot t;
    const fs::path build = t.dir / "new" / "deki-editor" / "build";
    fs::create_directories(build);
    const std::string oldBuild = Generic(t.dir / "old" / "deki-editor" / "build");
    {
        std::ofstream f(build / "CMakeCache.txt", std::ios::binary);
        f << "CMAKE_CACHEFILE_DIR:INTERNAL=" << oldBuild << "\n"
          << "DEKI_SDL3_INCLUDE_DIR:PATH=" << oldBuild << "/_deps/sdl3-src/include\n";
    }

    EXPECT_EQ(ReadCMakeCachePath(build.string(), "DEKI_SDL3_INCLUDE_DIR"),
              Generic(build / "_deps" / "sdl3-src" / "include"));
}

TEST(PathRelocation, ACachePathIsReturnedAsWrittenWhenNothingMoved)
{
    TempRoot t;
    const fs::path build = t.dir / "build";
    fs::create_directories(build);
    const std::string value = Generic(build) + "/_deps/sdl3-src/include";
    {
        std::ofstream f(build / "CMakeCache.txt", std::ios::binary);
        f << "CMAKE_CACHEFILE_DIR:INTERNAL=" << Generic(build) << "\n"
          << "DEKI_SDL3_INCLUDE_DIR:PATH=" << value << "\n";
    }

    EXPECT_EQ(ReadCMakeCachePath(build.string(), "DEKI_SDL3_INCLUDE_DIR"), value);
    EXPECT_EQ(ReadCMakeCachePath(build.string(), "MISSING"), "");
}
