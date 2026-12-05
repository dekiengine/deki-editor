// A platform's own values for project settings (PlatformSettings.h), with
// the engine's own Core section: every test build has it.

#include <gtest/gtest.h>

#include "core/PlatformSettings.h"
#include "core/commands/PlatformSettingCommand.h"

#include <deki-editor/Paths.h>
#include <deki-editor/build/PlatformTemplates.h>
#include <deki/ProjectSettings.h>
#include <deki/reflection/SettingsRegistry.h>
#include <deki/settings/CoreProjectSettings.h>

#include <filesystem>
#include <fstream>
#include <string>

using DekiEditor::PlatformSettingsView;
namespace PlatformSettings = DekiEditor::PlatformSettings;

namespace
{

namespace fs = std::filesystem;

// An empty project folder, removed when the test ends, and the project's own
// frame rate put back as it was.
class PlatformSettingsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_Root = fs::temp_directory_path() / "deki-platform-settings-test";
        std::error_code ec;
        fs::remove_all(m_Root, ec);
        fs::create_directories(m_Root);
        m_Core = Deki::SettingsRegistry::Instance().Get<Deki::CoreProjectSettings>();
        ASSERT_NE(m_Core, nullptr);
        m_TargetFps = m_Core->targetFps;
        m_CapFps = m_Core->capFps;
        m_Core->targetFps = 60;
        m_Core->capFps = true;
    }

    void TearDown() override
    {
        m_Core->targetFps = m_TargetFps;
        m_Core->capFps = m_CapFps;
        std::error_code ec;
        fs::remove_all(m_Root, ec);
    }

    std::string Root() const { return m_Root.string(); }

    fs::path m_Root;
    Deki::CoreProjectSettings* m_Core = nullptr;
    int32_t m_TargetFps = 0;
    bool m_CapFps = true;
};

}  // namespace

TEST_F(PlatformSettingsTest, AValueOfItsOwnGoesInThePlatformsFile)
{
    std::string why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 30, why)) << why;

    const fs::path file = m_Root / "platforms" / "handheld" / "settings" / "core.json";
    EXPECT_EQ(PlatformSettings::FilePath(Root(), "handheld", "Core"), file);
    std::ifstream in(file);
    ASSERT_TRUE(in.is_open());
    const nlohmann::json saved = nlohmann::json::parse(in);
    // Only what the platform changes: the section's other property is not there.
    EXPECT_EQ(saved, nlohmann::json({ { "Core", { { "targetFps", 30 } } } }));
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));
    // Another platform has nothing of its own, and the project's value stays.
    EXPECT_TRUE(PlatformSettings::Values(Root(), "desktop", "Core").empty());
    EXPECT_EQ(m_Core->targetFps, 60);
}

TEST_F(PlatformSettingsTest, ABuildSeesItsPlatformsValuesOverTheProjects)
{
    std::string why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 30, why)) << why;

    const PlatformSettingsView handheld(Root(), "handheld");
    ASSERT_NE(handheld.Get<Deki::CoreProjectSettings>(), nullptr);
    EXPECT_EQ(handheld.Get<Deki::CoreProjectSettings>()->targetFps, 30);
    // What it does not change is the project's, as it is now.
    EXPECT_TRUE(handheld.Get<Deki::CoreProjectSettings>()->capFps);
    ASSERT_EQ(handheld.Changes().size(), 1u);
    EXPECT_EQ(handheld.Changes()[0], "Core.targetFps = 30");
    ASSERT_NE(handheld.Instances(), nullptr);

    // A platform with nothing of its own, and the editor itself, read the registry's.
    const PlatformSettingsView desktop(Root(), "desktop");
    EXPECT_EQ(desktop.Get<Deki::CoreProjectSettings>(), m_Core);
    EXPECT_EQ(desktop.Instances(), nullptr);
    const PlatformSettingsView editor(Root(), "");
    EXPECT_EQ(editor.Get<Deki::CoreProjectSettings>(), m_Core);

    // The registry's own instance, the project's value, was never touched.
    EXPECT_EQ(m_Core->targetFps, 60);
}

TEST_F(PlatformSettingsTest, TheProjectDataABuildShipsHoldsItsPlatformsValue)
{
    std::string why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 30, why)) << why;
    const PlatformSettingsView handheld(Root(), "handheld");

    const auto shipped = [](const Deki::Component* const* settings)
    {
        const std::vector<uint8_t> bytes =
            Deki::ProjectSettings::Write(Deki::Storage::Internal, 0, nullptr, nullptr, nullptr, 0, 0.0f, settings);
        int32_t fps = -1;
        EXPECT_TRUE(Deki::ProjectSettings::Load(bytes.data(), bytes.size()));
        EXPECT_TRUE(Deki::ProjectSettings::ReadPackageSettingInt32("Core", "targetFps", fps));
        Deki::ProjectSettings::Unload();
        return fps;
    };
    EXPECT_EQ(shipped(handheld.Instances()), 30);
    m_Core->targetFps = 60;  // whatever loading did to the registry's
    EXPECT_EQ(shipped(nullptr), 60);
}

// The board says what it can afford: the package that ships a platform ships
// that platform's values with it, and they come into the project with it.
TEST_F(PlatformSettingsTest, ABoardsPackageShipsItsValuesWithThePlatform)
{
    const fs::path shipped =
        fs::path(DekiEditor::GetPackagesDirectory(Root())) / "pkg-board" / "platforms" / "handheld";
    fs::create_directories(shipped / "settings");
    std::ofstream(shipped / "handheld.json", std::ios::binary) << "{\"id\":\"handheld\"}";
    std::ofstream(shipped / "settings" / "core.json", std::ios::binary) << "{\"Core\": {\"targetFps\": 30}}";

    std::string detail;
    ASSERT_EQ(DekiEditor::AdoptPlatformTemplate(Root(), "handheld", detail), DekiEditor::AdoptPlatformResult::Adopted);
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));
    const PlatformSettingsView handheld(Root(), "handheld");
    EXPECT_EQ(handheld.Get<Deki::CoreProjectSettings>()->targetFps, 30);

    // From there the value is the project's to change, and the platform then
    // differs from what its package ships.
    std::string why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 20, why)) << why;
    EXPECT_TRUE(DekiEditor::GetPlatformOrigin(Root(), "handheld").modified);
}

TEST_F(PlatformSettingsTest, ClearingGivesTheProjectsValueBack)
{
    std::string why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 30, why)) << why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "capFps", false, why)) << why;
    ASSERT_TRUE(PlatformSettings::Clear(Root(), "handheld", "Core", "targetFps", why)) << why;
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "capFps", false } }));
    {
        const PlatformSettingsView handheld(Root(), "handheld");
        EXPECT_EQ(handheld.Get<Deki::CoreProjectSettings>()->targetFps, 60);
        EXPECT_FALSE(handheld.Get<Deki::CoreProjectSettings>()->capFps);
    }

    // The last one gone, nothing of the platform's is left in the project.
    ASSERT_TRUE(PlatformSettings::Clear(Root(), "handheld", "Core", "capFps", why)) << why;
    EXPECT_FALSE(fs::exists(m_Root / "platforms" / "handheld" / "settings"));
    // Clearing what was never set is no error.
    EXPECT_TRUE(PlatformSettings::Clear(Root(), "handheld", "Core", "capFps", why)) << why;
}

// What the Project Settings panel shows with a device chosen: every value of
// a section, the project's with the device's own over them.
TEST_F(PlatformSettingsTest, ASectionCopyHoldsTheProjectsValuesWithThePlatformsOver)
{
    std::string why;
    ASSERT_TRUE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 30, why)) << why;

    Deki::Component* copy = PlatformSettings::SectionCopy(Root(), "handheld", "Core");
    ASSERT_NE(copy, nullptr);
    EXPECT_NE(copy, static_cast<Deki::Component*>(m_Core));
    EXPECT_EQ(static_cast<Deki::CoreProjectSettings*>(copy)->targetFps, 30);
    EXPECT_TRUE(static_cast<Deki::CoreProjectSettings*>(copy)->capFps);
    // Changing the copy changes neither the project's values nor the file.
    static_cast<Deki::CoreProjectSettings*>(copy)->targetFps = 15;
    delete copy;
    EXPECT_EQ(m_Core->targetFps, 60);
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));

    // A platform with nothing of its own has the project's, in a copy too.
    copy = PlatformSettings::SectionCopy(Root(), "desktop", "Core");
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(static_cast<Deki::CoreProjectSettings*>(copy)->targetFps, 60);
    delete copy;
    EXPECT_EQ(PlatformSettings::SectionCopy(Root(), "handheld", "Nope"), nullptr);
}

// An edit in the panel: the device gets a value of its own, undo takes it
// away again, and the row menu gives the project's value back.
TEST_F(PlatformSettingsTest, AnEditInThePanelIsUndone)
{
    int applied = 0;
    const auto onApplied = [&applied]() { ++applied; };
    const nlohmann::json none;

    DekiEditor::PlatformSettingCommand give(Root(), "handheld", "Core", "targetFps", "Target Fps", none, 30, onApplied);
    give.Execute();
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));
    give.Undo();
    EXPECT_TRUE(PlatformSettings::Values(Root(), "handheld", "Core").empty());
    EXPECT_FALSE(fs::exists(m_Root / "platforms" / "handheld" / "settings"));
    give.Redo();
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));

    // Another edit of the same value goes back to the one before it.
    DekiEditor::PlatformSettingCommand change(Root(), "handheld", "Core", "targetFps", "Target Fps", 30, 20, onApplied);
    change.Execute();
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 20 } }));
    change.Undo();
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));

    DekiEditor::PlatformSettingCommand back(Root(), "handheld", "Core", "targetFps", "Target Fps", 30, none, onApplied);
    back.Execute();
    EXPECT_TRUE(PlatformSettings::Values(Root(), "handheld", "Core").empty());
    back.Undo();
    EXPECT_EQ(PlatformSettings::Values(Root(), "handheld", "Core"), nlohmann::json({ { "targetFps", 30 } }));

    // Whoever shows the values hears of every change, to read them again.
    EXPECT_EQ(applied, 7);
    EXPECT_EQ(m_Core->targetFps, 60);
}

TEST_F(PlatformSettingsTest, RefusesWhatIsNotThere)
{
    std::string why;
    EXPECT_FALSE(PlatformSettings::Set(Root(), "handheld", "Nope", "targetFps", 30, why));
    EXPECT_NE(why.find("Core"), std::string::npos) << "says which sections there are: " << why;
    EXPECT_FALSE(PlatformSettings::Set(Root(), "handheld", "Core", "nope", 30, why));
    EXPECT_FALSE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", "fast", why));
    EXPECT_FALSE(PlatformSettings::Set(Root(), "", "Core", "targetFps", 30, why));
    EXPECT_FALSE(PlatformSettings::Set(Root(), "../elsewhere", "Core", "targetFps", 30, why));
    EXPECT_FALSE(fs::exists(m_Root / "platforms"));
}

// A file that does not parse (a merge conflict) is left as it is: the
// platform reads the project's values, and setting one says why it cannot.
TEST_F(PlatformSettingsTest, AConflictedFileIsNotWrittenOver)
{
    const fs::path file = PlatformSettings::FilePath(Root(), "handheld", "Core");
    fs::create_directories(file.parent_path());
    const std::string conflicted = "{\n<<<<<<< HEAD\n  \"Core\": {\"targetFps\": 30}\n=======\n>>>>>>> theirs\n}\n";
    std::ofstream(file, std::ios::binary) << conflicted;

    std::string why;
    EXPECT_FALSE(PlatformSettings::Set(Root(), "handheld", "Core", "targetFps", 20, why));
    EXPECT_FALSE(why.empty());
    const PlatformSettingsView handheld(Root(), "handheld");
    EXPECT_EQ(handheld.Get<Deki::CoreProjectSettings>()->targetFps, 60);

    std::ifstream in(file, std::ios::binary);
    const std::string after((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(after, conflicted);
}
