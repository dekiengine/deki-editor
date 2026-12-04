#pragma once

// A platform's own values for properties of a scene's objects.
//
// All of a project's platforms share its scenes. Where one needs another
// value of a component's property (a handheld's ground drawn coarser, its far
// models sooner), the project keeps that value for that platform alone, in
// the platform's folder beside its definition and its settings
// (PlatformSettings.h), platforms/<platform id>/scenes.json:
//
//     { "<scene guid>": {
//         "scene": "assets/scenes/meadow.scene",
//         "objects": { "911": {
//             "name": "Ground",
//             "components": { "DekiTerrain::TerrainComponent": { "pixelError": 5.0 } } } } } }
//
// The scene's guid and the object's id are what count; the scene's path and
// the object's name are there for whoever reads the file.
//
// The values are laid over the scene's JSON when that platform's build
// compiles the scene, as objects a platform cannot have are left out of it
// (SceneTargetFilter.h): the scene file is never changed, and neither the
// runtime nor a package learns that platforms exist. The editor shows and
// plays the project's values. A scene instanced into another one keeps the
// project's values there.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace DekiEditor
{

namespace PlatformSceneValues
{

/// The file that holds `platformId`'s values for every scene.
std::filesystem::path FilePath(const std::string& projectRoot, const std::string& platformId);

/// What `platformId` changes in the scene `sceneGuid`: its "objects", each
/// object's id to its components' own values. Empty when it changes nothing.
nlohmann::json ValuesFor(const std::string& projectRoot, const std::string& platformId, const std::string& sceneGuid);

/// One value a platform is to have: which scene, object, component and
/// property, and the path and name written beside them for the reader.
struct Place
{
    std::string sceneGuid;
    std::string scenePath;  // relative to the project
    int64_t objectId = 0;
    std::string objectName;
    std::string componentType;  // full name, as a scene file's "type"
    std::string property;
};

/// Gives `platformId` its own value at `place` and saves it. False, and
/// `why`, for a component type or property there is not, a value the
/// property does not take, or a file that cannot be written.
bool Set(const std::string& projectRoot, const std::string& platformId, const Place& place, const nlohmann::json& value,
         std::string& why);

/// Takes `platformId`'s own value at `place` away, so it has the scene's
/// again. True when it had none. What is left empty goes, the file included.
bool Clear(const std::string& projectRoot, const std::string& platformId, const Place& place, std::string& why);

/// Lays `values` (ValuesFor) over `scene`, a scene file's JSON. Returns how
/// many properties were given the platform's value; `notes` names each one
/// whose object or component the scene no longer has.
int Apply(nlohmann::json& scene, const nlohmann::json& values, std::vector<std::string>& notes);

}  // namespace PlatformSceneValues

}  // namespace DekiEditor
