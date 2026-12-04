#include "PlatformSceneValues.h"

#include <fstream>

#include <deki-editor/FileIO.h>
#include <deki/Component.h>
#include <deki/Scene.h>
#include <deki/reflection/ComponentRegistry.h>
#include <deki/reflection/Property.h>

namespace DekiEditor
{

namespace
{

namespace fs = std::filesystem;

bool IsPlatformId(const std::string& platformId)
{
    // The id names a folder: nothing that could leave platforms/.
    return !platformId.empty() && platformId.find_first_of("/\\:") == std::string::npos && platformId != "." &&
           platformId != "..";
}

// The platform's file, or an empty object when there is none. `unreadable`
// when it is there and is not a JSON object: it is then left as it is.
nlohmann::json ReadFile(const fs::path& path, bool& unreadable)
{
    unreadable = false;
    std::ifstream in(path);
    if (!in.is_open())
    {
        return nlohmann::json::object();
    }
    nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_object())
    {
        return j;
    }
    unreadable = true;
    return nlohmann::json::object();
}

// Writes `file` back, or removes it once it holds nothing.
bool WriteFile(const fs::path& path, const nlohmann::json& file, std::string& why)
{
    std::error_code ec;
    if (file.empty())
    {
        fs::remove(path, ec);
        return true;
    }
    fs::create_directories(path.parent_path(), ec);
    std::string err;
    if (!AtomicWriteFile(path.string(), file.dump(2) + "\n", err))
    {
        why = "could not save " + path.string() + ": " + err;
        return false;
    }
    return true;
}

// The object with `id` under `node`, a scene's "objects" or an object's
// "children"; nullptr when there is none.
nlohmann::json* ObjectWithId(nlohmann::json& node, int64_t id)
{
    if (!node.is_array())
    {
        return nullptr;
    }
    for (auto& object : node)
    {
        if (!object.is_object())
        {
            continue;
        }
        const auto own = object.find("id");
        if (own != object.end() && own->is_number_integer() && own->get<int64_t>() == id)
        {
            return &object;
        }
        const auto children = object.find("children");
        if (children != object.end())
        {
            if (nlohmann::json* found = ObjectWithId(*children, id))
            {
                return found;
            }
        }
    }
    return nullptr;
}

}  // namespace

namespace PlatformSceneValues
{

fs::path FilePath(const std::string& projectRoot, const std::string& platformId)
{
    return fs::path(projectRoot) / "platforms" / platformId / "scenes.json";
}

nlohmann::json ValuesFor(const std::string& projectRoot, const std::string& platformId, const std::string& sceneGuid)
{
    if (platformId.empty() || sceneGuid.empty())
    {
        return nlohmann::json::object();
    }
    bool unreadable = false;
    const nlohmann::json file = ReadFile(FilePath(projectRoot, platformId), unreadable);
    const auto scene = file.find(sceneGuid);
    if (scene == file.end() || !scene->is_object())
    {
        return nlohmann::json::object();
    }
    const auto objects = scene->find("objects");
    return objects != scene->end() && objects->is_object() ? *objects : nlohmann::json::object();
}

bool Set(const std::string& projectRoot, const std::string& platformId, const Place& place, const nlohmann::json& value,
         std::string& why)
{
    if (!IsPlatformId(platformId))
    {
        why = "'" + platformId + "' is not a platform id";
        return false;
    }
    if (place.sceneGuid.empty())
    {
        why = "the scene has no guid";
        return false;
    }
    const Deki::ComponentMeta* meta = Deki::ComponentRegistry::Instance().GetMeta(place.componentType);
    if (!meta)
    {
        why = "No component type '" + place.componentType + "' (its full name, as a scene file's \"type\")";
        return false;
    }
    const Deki::PropertyInfo* prop = Deki::Scene::FindProperty(*meta, place.property);
    if (!prop)
    {
        why = place.componentType + " has no property '" + place.property + "'";
        return false;
    }
    // Read into a component of its own, so the file holds the value as the
    // property writes it and never one the property would not take.
    Deki::Component* scratch = meta->createFunc ? meta->createFunc() : nullptr;
    if (!scratch)
    {
        why = place.componentType + " cannot be made";
        return false;
    }
    const bool taken = Deki::Scene::PropertyFromJson(scratch, *prop, value);
    const nlohmann::json stored = taken ? Deki::Scene::PropertyToJson(scratch, *prop) : nlohmann::json();
    delete scratch;
    if (!taken)
    {
        why = "'" + value.dump() + "' is not a value " + place.property + " takes";
        return false;
    }

    const fs::path path = FilePath(projectRoot, platformId);
    bool unreadable = false;
    nlohmann::json file = ReadFile(path, unreadable);
    if (unreadable)
    {
        why = path.string() + " could not be read (a merge conflict?); it is left as it is";
        return false;
    }
    nlohmann::json& scene = file[place.sceneGuid];
    if (!place.scenePath.empty())
    {
        scene["scene"] = place.scenePath;
    }
    nlohmann::json& object = scene["objects"][std::to_string(place.objectId)];
    if (!place.objectName.empty())
    {
        object["name"] = place.objectName;
    }
    object["components"][place.componentType][place.property] = stored;
    return WriteFile(path, file, why);
}

bool Clear(const std::string& projectRoot, const std::string& platformId, const Place& place, std::string& why)
{
    if (platformId.empty())
    {
        return true;
    }
    const fs::path path = FilePath(projectRoot, platformId);
    bool unreadable = false;
    nlohmann::json file = ReadFile(path, unreadable);
    if (unreadable)
    {
        why = path.string() + " could not be read (a merge conflict?); it is left as it is";
        return false;
    }
    const std::string id = std::to_string(place.objectId);
    const auto has = [](const nlohmann::json& in, const std::string& key)
    { return in.is_object() && in.contains(key) && in[key].is_object(); };
    if (!has(file, place.sceneGuid) || !has(file[place.sceneGuid], "objects") ||
        !has(file[place.sceneGuid]["objects"], id) || !has(file[place.sceneGuid]["objects"][id], "components") ||
        !has(file[place.sceneGuid]["objects"][id]["components"], place.componentType) ||
        !file[place.sceneGuid]["objects"][id]["components"][place.componentType].contains(place.property))
    {
        return true;
    }
    // The value, then whatever it leaves empty round it.
    nlohmann::json& scene = file[place.sceneGuid];
    nlohmann::json& objects = scene["objects"];
    nlohmann::json& components = objects[id]["components"];
    components[place.componentType].erase(place.property);
    if (components[place.componentType].empty())
    {
        components.erase(place.componentType);
    }
    if (components.empty())
    {
        objects.erase(id);
    }
    if (objects.empty())
    {
        file.erase(place.sceneGuid);
    }
    return WriteFile(path, file, why);
}

int Apply(nlohmann::json& scene, const nlohmann::json& values, std::vector<std::string>& notes)
{
    int applied = 0;
    if (!values.is_object() || !scene.is_object() || !scene.contains("objects"))
    {
        return applied;
    }
    for (const auto& [id, own] : values.items())
    {
        if (!own.is_object() || !own.contains("components") || !own["components"].is_object())
        {
            continue;
        }
        const std::string called = own.value("name", std::string()) + " (id " + id + ")";
        nlohmann::json* object = nullptr;
        try
        {
            object = ObjectWithId(scene["objects"], std::stoll(id));
        }
        catch (const std::exception&)
        {
            object = nullptr;
        }
        if (!object)
        {
            notes.push_back("the object " + called + " is no longer in the scene");
            continue;
        }
        for (const auto& [type, properties] : own["components"].items())
        {
            if (!properties.is_object())
            {
                continue;
            }
            // Every component of that type on the object: there is one,
            // but for the few types an object may hold twice.
            bool found = false;
            const auto components = object->find("components");
            if (components != object->end() && components->is_array())
            {
                for (auto& component : *components)
                {
                    if (!component.is_object() || component.value("type", std::string()) != type)
                    {
                        continue;
                    }
                    found = true;
                    for (const auto& [property, value] : properties.items())
                    {
                        component["properties"][property] = value;
                        ++applied;
                    }
                }
            }
            if (!found)
            {
                notes.push_back(called + " no longer has a " + type);
            }
        }
    }
    return applied;
}

}  // namespace PlatformSceneValues

}  // namespace DekiEditor
