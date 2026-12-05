#include "PlatformSettings.h"

#include "SettingsOwnership.h"

#include <algorithm>
#include <cctype>
#include <fstream>

#include <deki-editor/FileIO.h>
#include <deki/LogSystem.h>
#include <deki/Scene.h>
#include <deki/reflection/SettingsRegistry.h>

namespace DekiEditor
{

namespace
{

namespace fs = std::filesystem;

const Deki::SettingsTypeInfo* SectionNamed(const std::string& section, std::string& known)
{
    const Deki::SettingsTypeInfo* found = nullptr;
    for (const auto& info : Deki::SettingsRegistry::Instance().GetAll())
    {
        if (!info.sectionName || !info.meta || !info.instance)
        {
            continue;
        }
        known += (known.empty() ? "" : ", ") + std::string(info.sectionName);
        if (section == info.sectionName)
        {
            found = &info;
        }
    }
    return found;
}

// A platform's file, or an empty object when there is none. `unreadable`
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

// The platform's folder in the project, where its definition is.
fs::path PlatformFolder(const std::string& projectRoot, const std::string& platformId)
{
    return fs::path(projectRoot) / "platforms" / platformId;
}

// Writes `file` back, or removes it once it holds nothing.
bool WriteFile(const fs::path& path, const nlohmann::json& file, const fs::path& platformFolder, std::string& why)
{
    std::error_code ec;
    if (file.empty())
    {
        fs::remove(path, ec);
        // The folders it leaves empty go with it, the platform's own never.
        for (fs::path dir = path.parent_path(); dir != platformFolder && fs::is_empty(dir, ec) && !ec;
             dir = dir.parent_path())
        {
            fs::remove(dir, ec);
        }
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

// A new instance of a section holding the project's values.
Deki::Component* ProjectsCopy(const Deki::SettingsTypeInfo& info)
{
    Deki::Component* copy = info.meta->createFunc ? info.meta->createFunc() : nullptr;
    if (!copy)
    {
        return nullptr;
    }
    for (const Deki::PropertyInfo* each : Deki::Scene::AllProperties(*info.meta))
    {
        Deki::Scene::PropertyFromJson(copy, *each, Deki::Scene::PropertyToJson(info.instance, *each));
    }
    return copy;
}

}  // namespace

namespace PlatformSettings
{

fs::path FilePath(const std::string& projectRoot, const std::string& platformId, const std::string& section)
{
    const fs::path root = PlatformFolder(projectRoot, platformId) / "settings";
    const std::string owner = SettingsOwnership::OwnerOf(section);
    if (owner.empty())
    {
        return root / "core.json";
    }
    std::string lower = section;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return root / "packages" / owner / (lower + ".json");
}

nlohmann::json Values(const std::string& projectRoot, const std::string& platformId, const std::string& section)
{
    if (platformId.empty())
    {
        return nlohmann::json::object();
    }
    bool unreadable = false;
    const nlohmann::json file = ReadFile(FilePath(projectRoot, platformId, section), unreadable);
    const auto it = file.find(section);
    return it != file.end() && it->is_object() ? *it : nlohmann::json::object();
}

Deki::Component* SectionCopy(const std::string& projectRoot, const std::string& platformId, const std::string& section)
{
    std::string known;
    const Deki::SettingsTypeInfo* info = SectionNamed(section, known);
    Deki::Component* copy = info ? ProjectsCopy(*info) : nullptr;
    if (!copy)
    {
        return nullptr;
    }
    const nlohmann::json values = Values(projectRoot, platformId, section);
    for (const Deki::PropertyInfo* prop : Deki::Scene::AllProperties(*info->meta))
    {
        const auto own = values.find(prop->name);
        if (own != values.end())
        {
            // A value the property does not take leaves the project's.
            Deki::Scene::PropertyFromJson(copy, *prop, *own);
        }
    }
    return copy;
}

bool Set(const std::string& projectRoot, const std::string& platformId, const std::string& section,
         const std::string& property, const nlohmann::json& value, std::string& why)
{
    // The id names a folder: nothing that could leave platforms/.
    if (platformId.empty() || platformId.find_first_of("/\\:") != std::string::npos || platformId == "." ||
        platformId == "..")
    {
        why = "'" + platformId + "' is not a platform id";
        return false;
    }
    std::string known;
    const Deki::SettingsTypeInfo* info = SectionNamed(section, known);
    if (!info)
    {
        why = "No settings section '" + section + "' (there are: " + known + ")";
        return false;
    }
    const Deki::PropertyInfo* prop = Deki::Scene::FindProperty(*info->meta, property);
    if (!prop)
    {
        why = "Section '" + section + "' has no property '" + property + "'";
        return false;
    }
    // Read into an instance of its own, so the file holds the value as the
    // property writes it and never one the property would not take.
    Deki::Component* scratch = info->meta->createFunc ? info->meta->createFunc() : nullptr;
    if (!scratch)
    {
        why = "Section '" + section + "' cannot be made";
        return false;
    }
    const bool taken = Deki::Scene::PropertyFromJson(scratch, *prop, value);
    const nlohmann::json stored = taken ? Deki::Scene::PropertyToJson(scratch, *prop) : nlohmann::json();
    delete scratch;
    if (!taken)
    {
        why = "'" + value.dump() + "' is not a value " + property + " takes";
        return false;
    }

    const fs::path path = FilePath(projectRoot, platformId, section);
    bool unreadable = false;
    nlohmann::json file = ReadFile(path, unreadable);
    if (unreadable)
    {
        why = path.string() + " could not be read (a merge conflict?); it is left as it is";
        return false;
    }
    if (!file[section].is_object())
    {
        file[section] = nlohmann::json::object();
    }
    file[section][property] = stored;
    return WriteFile(path, file, PlatformFolder(projectRoot, platformId), why);
}

bool Clear(const std::string& projectRoot, const std::string& platformId, const std::string& section,
           const std::string& property, std::string& why)
{
    if (platformId.empty())
    {
        return true;
    }
    const fs::path path = FilePath(projectRoot, platformId, section);
    bool unreadable = false;
    nlohmann::json file = ReadFile(path, unreadable);
    if (unreadable)
    {
        why = path.string() + " could not be read (a merge conflict?); it is left as it is";
        return false;
    }
    const auto it = file.find(section);
    if (it == file.end() || !it->is_object() || !it->contains(property))
    {
        return true;
    }
    it->erase(property);
    if (it->empty())
    {
        file.erase(section);
    }
    return WriteFile(path, file, PlatformFolder(projectRoot, platformId), why);
}

}  // namespace PlatformSettings

PlatformSettingsView::PlatformSettingsView(const std::string& projectRoot, const std::string& platformId)
{
    const auto& sections = Deki::SettingsRegistry::Instance().GetAll();
    m_Instances.assign(sections.size(), nullptr);
    if (platformId.empty())
    {
        return;
    }
    for (size_t s = 0; s < sections.size(); ++s)
    {
        const Deki::SettingsTypeInfo& info = sections[s];
        if (!info.sectionName || !info.meta || !info.instance || !info.meta->createFunc)
        {
            continue;
        }
        const nlohmann::json values = PlatformSettings::Values(projectRoot, platformId, info.sectionName);
        if (values.empty())
        {
            continue;
        }
        Deki::Component* copy = nullptr;
        for (const Deki::PropertyInfo* prop : Deki::Scene::AllProperties(*info.meta))
        {
            const auto own = values.find(prop->name);
            if (own == values.end())
            {
                continue;
            }
            if (!copy)
            {
                // The project's values first, then the platform's over them.
                copy = ProjectsCopy(info);
                if (!copy)
                {
                    break;
                }
            }
            if (Deki::Scene::PropertyFromJson(copy, *prop, *own))
            {
                m_Changes.push_back(std::string(info.sectionName) + "." + prop->name + " = " +
                                    Deki::Scene::PropertyToJson(copy, *prop).dump());
            }
            else
            {
                DEKI_LOG_WARNING("Platform '%s' gives %s.%s a value it does not take (%s); the project's is used",
                                 platformId.c_str(), info.sectionName, prop->name, own->dump().c_str());
            }
        }
        if (copy)
        {
            m_Owned.push_back(copy);
            m_Instances[s] = copy;
        }
    }
}

PlatformSettingsView::~PlatformSettingsView()
{
    for (Deki::Component* copy : m_Owned)
    {
        delete copy;
    }
}

const Deki::Component* PlatformSettingsView::Section(uint32_t typeId) const
{
    const auto& sections = Deki::SettingsRegistry::Instance().GetAll();
    for (size_t s = 0; s < sections.size() && s < m_Instances.size(); ++s)
    {
        if (sections[s].meta && sections[s].meta->typeId == typeId)
        {
            return m_Instances[s] ? m_Instances[s] : sections[s].instance;
        }
    }
    return nullptr;
}

}  // namespace DekiEditor
