// A platform's own values for properties of a scene's objects
// (PlatformSceneValues.h), with the tests' own component: other tests empty
// the registry of the engine's.

#include <gtest/gtest.h>

#include "../mocks/MockComponent.h"
#include "core/PlatformSceneValues.h"

#include <filesystem>
#include <fstream>
#include <string>

using DekiEditor::Tests::MockComponent;
namespace PlatformSceneValues = DekiEditor::PlatformSceneValues;

namespace
{

namespace fs = std::filesystem;

const char* const kScene = "11111111-2222-3333-4444-555555555555";
// The mock component, as a scene file names it.
const char* Type()
{
    return MockComponent::kComponentMeta.serializedName;
}

// A scene of two objects, the second inside the first, each with a mock component.
nlohmann::json HudScene()
{
    const auto component = [](float x)
    {
        return nlohmann::json{ { "type", Type() },
                               { "properties", { { "gappedEnum", "Off" }, { "floatValue", x }, { "intValue", 0 } } } };
    };
    nlohmann::json inner = { { "id", 20 }, { "name", "Score" }, { "components", { component(2.0f) } } };
    nlohmann::json outer = {
        { "id", 10 }, { "name", "Hud" }, { "components", { component(1.0f) } }, { "children", { inner } }
    };
    return { { "formatVersion", 1 }, { "objects", { outer } } };
}

PlatformSceneValues::Place At(int64_t objectId, const std::string& property)
{
    PlatformSceneValues::Place place;
    place.sceneGuid = kScene;
    place.scenePath = "assets/scenes/hud.scene";
    place.objectId = objectId;
    place.objectName = objectId == 10 ? "Hud" : "Score";
    place.componentType = Type();
    place.property = property;
    return place;
}

class PlatformSceneValuesTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_Root = fs::temp_directory_path() / "deki-platform-scene-values-test";
        std::error_code ec;
        fs::remove_all(m_Root, ec);
        fs::create_directories(m_Root);
        MockComponent::Register();
    }

    void TearDown() override
    {
        MockComponent::Unregister();
        std::error_code ec;
        fs::remove_all(m_Root, ec);
    }

    std::string Root() const { return m_Root.string(); }

    fs::path m_Root;
};

}  // namespace

TEST_F(PlatformSceneValuesTest, AValueOfItsOwnGoesInThePlatformsFile)
{
    std::string why;
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(20, "floatValue"), 4.5, why)) << why;
    // An enum is kept by name, as a scene file keeps it, whichever way it was given.
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(20, "gappedEnum"), 10, why)) << why;

    const fs::path file = m_Root / "platforms" / "handheld" / "scenes.json";
    EXPECT_EQ(PlatformSceneValues::FilePath(Root(), "handheld"), file);
    std::ifstream in(file);
    ASSERT_TRUE(in.is_open());
    const nlohmann::json saved = nlohmann::json::parse(in);
    const nlohmann::json own = { { "floatValue", 4.5 }, { "gappedEnum", "Low" } };
    EXPECT_EQ(saved[kScene]["scene"], "assets/scenes/hud.scene");
    EXPECT_EQ(saved[kScene]["objects"]["20"]["name"], "Score");
    EXPECT_EQ(saved[kScene]["objects"]["20"]["components"][Type()], own);

    EXPECT_EQ(PlatformSceneValues::ValuesFor(Root(), "handheld", kScene)["20"]["components"][Type()], own);
    EXPECT_TRUE(PlatformSceneValues::ValuesFor(Root(), "desktop", kScene).empty());
    EXPECT_TRUE(PlatformSceneValues::ValuesFor(Root(), "handheld", "another-scene").empty());
}

TEST_F(PlatformSceneValuesTest, ThePlatformsValuesAreLaidOverTheScene)
{
    std::string why;
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(20, "floatValue"), 4.5, why)) << why;
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(10, "gappedEnum"), "High", why)) << why;

    nlohmann::json scene = HudScene();
    std::vector<std::string> notes;
    EXPECT_EQ(PlatformSceneValues::Apply(scene, PlatformSceneValues::ValuesFor(Root(), "handheld", kScene), notes), 2);
    EXPECT_TRUE(notes.empty());
    const nlohmann::json& hud = scene["objects"][0];
    EXPECT_EQ(hud["components"][0]["properties"]["gappedEnum"], "High");
    EXPECT_EQ(hud["children"][0]["components"][0]["properties"]["floatValue"], 4.5);
    // What the platform does not change is the scene's.
    EXPECT_EQ(hud["components"][0]["properties"]["floatValue"], 1.0);
    EXPECT_EQ(hud["children"][0]["components"][0]["properties"]["gappedEnum"], "Off");

    // A platform with nothing of its own leaves the scene as it is.
    nlohmann::json same = HudScene();
    EXPECT_EQ(PlatformSceneValues::Apply(same, PlatformSceneValues::ValuesFor(Root(), "desktop", kScene), notes), 0);
    EXPECT_EQ(same, HudScene());
}

TEST_F(PlatformSceneValuesTest, AValueForSomethingGoneIsNamedAndLeftOut)
{
    std::string why;
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(20, "floatValue"), 4.5, why)) << why;
    PlatformSceneValues::Place gone = At(99, "floatValue");
    gone.objectName = "Lives";
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", gone, 1.0, why)) << why;

    // The inner object lost its component since, and object 99 was deleted.
    nlohmann::json scene = HudScene();
    scene["objects"][0]["children"][0]["components"] = nlohmann::json::array();
    const nlohmann::json before = scene;
    std::vector<std::string> notes;
    EXPECT_EQ(PlatformSceneValues::Apply(scene, PlatformSceneValues::ValuesFor(Root(), "handheld", kScene), notes), 0);
    EXPECT_EQ(scene, before);
    ASSERT_EQ(notes.size(), 2u);
    EXPECT_NE((notes[0] + notes[1]).find("Score"), std::string::npos);
    EXPECT_NE((notes[0] + notes[1]).find("Lives"), std::string::npos);
}

TEST_F(PlatformSceneValuesTest, ClearingGivesTheScenesValueBack)
{
    std::string why;
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(20, "floatValue"), 4.5, why)) << why;
    ASSERT_TRUE(PlatformSceneValues::Set(Root(), "handheld", At(20, "intValue"), 7, why)) << why;
    ASSERT_TRUE(PlatformSceneValues::Clear(Root(), "handheld", At(20, "floatValue"), why)) << why;
    EXPECT_EQ(PlatformSceneValues::ValuesFor(Root(), "handheld", kScene)["20"]["components"][Type()],
              nlohmann::json({ { "intValue", 7 } }));

    // The last one gone, nothing of the platform's is left in the project.
    ASSERT_TRUE(PlatformSceneValues::Clear(Root(), "handheld", At(20, "intValue"), why)) << why;
    EXPECT_FALSE(fs::exists(PlatformSceneValues::FilePath(Root(), "handheld")));
    // Clearing what was never set is no error.
    EXPECT_TRUE(PlatformSceneValues::Clear(Root(), "handheld", At(20, "intValue"), why)) << why;
}

TEST_F(PlatformSceneValuesTest, RefusesWhatIsNotThere)
{
    std::string why;
    PlatformSceneValues::Place place = At(20, "floatValue");
    place.componentType = "Nope::Component";
    EXPECT_FALSE(PlatformSceneValues::Set(Root(), "handheld", place, 1.0, why));
    EXPECT_FALSE(PlatformSceneValues::Set(Root(), "handheld", At(20, "nope"), 1.0, why));
    EXPECT_FALSE(PlatformSceneValues::Set(Root(), "handheld", At(20, "floatValue"), "far", why));
    EXPECT_FALSE(PlatformSceneValues::Set(Root(), "../elsewhere", At(20, "floatValue"), 1.0, why));
    place = At(20, "floatValue");
    place.sceneGuid.clear();
    EXPECT_FALSE(PlatformSceneValues::Set(Root(), "handheld", place, 1.0, why));
    EXPECT_FALSE(fs::exists(m_Root / "platforms"));
}
