#pragma once

// A platform's own values for project settings.
//
// A project's settings hold one value for every platform it builds for
// (settings/core.json, settings/packages/<package>/<section>.json). A platform
// that needs another value keeps it in files of its own, laid out the same
// way in its folder, platforms/<platform id>/settings/: one for each
// package's section, holding only the properties that platform changes.
// Whatever is not named there is the project's.
//
// So a package offers what can be turned down or off as ordinary settings
// (DEKI_SETTINGS_SECTION), one for each thing, and never learns which boards
// there are. The board says what it can afford: the package that ships a
// platform ships these files in its platforms/<id>/ folder, they come into
// the project with the platform, and from there they are the project's to
// change, update and restore as the rest of that folder (PlatformTemplates.h).
// A file for a package the project does not have is passed over.
//
// A build reads its platform's values through PlatformSettingsView, which
// leaves the registry's own instances alone: those are the project's values,
// and the editor draws with them while a build runs on another thread.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <deki/Component.h>
#include <deki/TypeId.h>
#include <deki/reflection/Property.h>
#include <nlohmann/json.hpp>

namespace DekiEditor
{

namespace PlatformSettings
{

/// The file that holds what `platformId` changes in `section`.
std::filesystem::path FilePath(const std::string& projectRoot, const std::string& platformId,
                               const std::string& section);

/// What `platformId` changes in `section`: each property's name and its
/// value, as a settings file holds one. Empty when it changes nothing.
nlohmann::json Values(const std::string& projectRoot, const std::string& platformId, const std::string& section);

/// `section` as `platformId` has it: a new instance holding the project's
/// values with the platform's own laid over them, for showing and editing
/// them. The caller deletes it. nullptr for a section there is not.
Deki::Component* SectionCopy(const std::string& projectRoot, const std::string& platformId, const std::string& section);

/// Gives `platformId` its own value of a setting and saves it. False, and
/// `why`, for a section or property there is not, a value the property does
/// not take, or a file that cannot be written.
bool Set(const std::string& projectRoot, const std::string& platformId, const std::string& section,
         const std::string& property, const nlohmann::json& value, std::string& why);

/// Takes `platformId`'s own value of a setting away, so it has the project's
/// again. True when it had none. A file left with nothing in it is removed.
bool Clear(const std::string& projectRoot, const std::string& platformId, const std::string& section,
           const std::string& property, std::string& why);

}  // namespace PlatformSettings

/// The settings as one platform has them: a copy of every section that
/// platform changes, its own values laid over the project's. For as long as
/// the view lives; made on the thread that uses it.
class PlatformSettingsView
{
public:
    /// An empty `platformId` (the editor itself) changes nothing.
    PlatformSettingsView(const std::string& projectRoot, const std::string& platformId);
    ~PlatformSettingsView();
    PlatformSettingsView(const PlatformSettingsView&) = delete;
    PlatformSettingsView& operator=(const PlatformSettingsView&) = delete;

    /// For ProjectSettings::Write: an instance for each section of the
    /// settings registry, in its order; nullptr where the platform changes
    /// nothing (or nullptr altogether when it changes nothing at all).
    const Deki::Component* const* Instances() const { return m_Owned.empty() ? nullptr : m_Instances.data(); }

    /// The section of type `typeId` as the platform has it; nullptr for a
    /// type that is not registered.
    const Deki::Component* Section(uint32_t typeId) const;

    /// The settings of type T as the platform has them.
    template <typename T>
    const T* Get() const
    {
        return static_cast<const T*>(Section(::Deki::TypeId<T>()));
    }

    /// What the platform changes, a line each ("Core.targetFps = 20"), for a
    /// build's log.
    const std::vector<std::string>& Changes() const { return m_Changes; }

private:
    std::vector<const Deki::Component*> m_Instances;  // beside the registry's sections
    std::vector<Deki::Component*> m_Owned;
    std::vector<std::string> m_Changes;
};

}  // namespace DekiEditor
