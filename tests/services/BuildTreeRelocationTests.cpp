// A project, or the engine it builds against, moved by hand: the CMake trees
// under generated/build that only build in the old place go when the project
// opens, and the ones that still fit stay.

#include <gtest/gtest.h>

#include "services/BuildTreeRelocation.h"

#include <filesystem>
#include <fstream>
#include <string>

using DekiEditor::BuildTreeReset;
using DekiEditor::ResetMovedBuildTrees;
namespace fs = std::filesystem;

namespace
{

class BuildTreeRelocationTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_Root = fs::temp_directory_path() / "deki_build_tree_relocation_test";
        std::error_code ec;
        fs::remove_all(m_Root, ec);
        m_Project = m_Root / "project";
        m_Build = m_Project / "generated" / "build";
        m_Engine = m_Root / "deki-editor" / "deki-engine";
        fs::create_directories(m_Build);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_Root, ec);
    }

    /// A CMake cache in `dir` that says it was written in `writtenIn`.
    static void WriteCache(const fs::path& dir, const fs::path& writtenIn, const std::string& extra = "")
    {
        fs::create_directories(dir);
        std::ofstream f(dir / "CMakeCache.txt", std::ios::binary);
        f << "CMAKE_CACHEFILE_DIR:INTERNAL=" << writtenIn.generic_string() << "\n" << extra;
    }

    /// The desktop tree as the editor leaves it, built here against `engine`.
    void WriteDesktopCache(const fs::path& engine)
    {
        WriteCache(m_Build, m_Build, "DEKI_ENGINE_PATH:UNINITIALIZED=" + engine.generic_string() + "\n");
    }

    fs::path m_Root;
    fs::path m_Project;
    fs::path m_Build;
    fs::path m_Engine;
};

}  // namespace

TEST_F(BuildTreeRelocationTest, AProjectWithoutABuildFolderIsLeftAlone)
{
    fs::remove_all(m_Build);
    const BuildTreeReset reset = ResetMovedBuildTrees(m_Project, m_Engine);
    EXPECT_TRUE(reset.removed.empty());
    EXPECT_TRUE(reset.reason.empty());
}

TEST_F(BuildTreeRelocationTest, TreesThatFitWhereThingsAreStay)
{
    WriteDesktopCache(m_Engine);
    const fs::path firmware = m_Build / "elecrow_crowpanel_advanced_9_p4" / "build";
    WriteCache(firmware, firmware);
    WriteCache(firmware / "bootloader", firmware / "bootloader");

    const BuildTreeReset reset = ResetMovedBuildTrees(m_Project, m_Engine);
    EXPECT_TRUE(reset.removed.empty());
    EXPECT_TRUE(reset.reason.empty());
    EXPECT_TRUE(fs::exists(m_Build / "CMakeCache.txt"));
    EXPECT_TRUE(fs::exists(firmware / "CMakeCache.txt"));
}

// Copied or moved: the desktop cache names the old folder, and CMake would
// refuse it ("CMakeCache.txt directory is different"). Everything under
// generated/build was made for the old place, firmware trees included.
TEST_F(BuildTreeRelocationTest, AMovedProjectLosesItsWholeBuildFolder)
{
    const fs::path oldBuild = m_Root / "old-place" / "project" / "generated" / "build";
    WriteCache(m_Build, oldBuild, "DEKI_ENGINE_PATH:UNINITIALIZED=" + m_Engine.generic_string() + "\n");
    WriteCache(m_Build / "native" / "build", oldBuild / "native" / "build");

    const BuildTreeReset reset = ResetMovedBuildTrees(m_Project, m_Engine);
    ASSERT_EQ(reset.removed.size(), 1u);
    EXPECT_FALSE(fs::exists(m_Build));
    EXPECT_NE(reset.reason.find("old-place/project"), std::string::npos) << reset.reason;
    EXPECT_TRUE(reset.failure.empty()) << reset.failure;
}

// The checkout moved: firmware builds compile engine sources by absolute path
// and would keep compiling the old ones. The desktop tree reconfigures by
// itself, so it stays.
TEST_F(BuildTreeRelocationTest, AMovedEngineLosesTheFirmwareTreesOnly)
{
    WriteDesktopCache(m_Root / "old-checkout" / "deki-engine");
    const fs::path esp = m_Build / "lilygo_t_deck" / "build";
    const fs::path pico = m_Build / "picocalc_pico" / "build";
    WriteCache(esp, esp);
    WriteCache(pico, pico);

    const BuildTreeReset reset = ResetMovedBuildTrees(m_Project, m_Engine);
    EXPECT_EQ(reset.removed.size(), 2u);
    EXPECT_FALSE(fs::exists(esp));
    EXPECT_FALSE(fs::exists(pico));
    EXPECT_TRUE(fs::exists(m_Build / "CMakeCache.txt"));
    EXPECT_TRUE(fs::exists(m_Build / "lilygo_t_deck")) << "only the platform's build tree goes";
    EXPECT_NE(reset.reason.find("old-checkout/deki-engine"), std::string::npos) << reset.reason;
}

TEST_F(BuildTreeRelocationTest, NoEngineToCompareSkipsTheEngineCheck)
{
    WriteDesktopCache(m_Root / "old-checkout" / "deki-engine");
    const fs::path esp = m_Build / "lilygo_t_deck" / "build";
    WriteCache(esp, esp);

    EXPECT_TRUE(ResetMovedBuildTrees(m_Project, {}).removed.empty());
    EXPECT_TRUE(fs::exists(esp));
}

// The desktop tree can be fresh while a firmware tree is not (the desktop one
// was cleaned and rebuilt). A sub-build, such as ESP-IDF's bootloader, counts.
TEST_F(BuildTreeRelocationTest, AFirmwareTreeMadeElsewhereGoesOnItsOwn)
{
    WriteDesktopCache(m_Engine);
    const fs::path moved = m_Build / "elecrow_crowpanel_advanced_9_p4" / "build";
    const fs::path fine = m_Build / "lilygo_t_deck" / "build";
    WriteCache(moved, moved);
    WriteCache(moved / "bootloader", m_Root / "old-place" / "bootloader");
    WriteCache(fine, fine);

    const BuildTreeReset reset = ResetMovedBuildTrees(m_Project, m_Engine);
    ASSERT_EQ(reset.removed.size(), 1u);
    EXPECT_FALSE(fs::exists(moved));
    EXPECT_TRUE(fs::exists(fine / "CMakeCache.txt"));
    EXPECT_FALSE(reset.reason.empty());
}
