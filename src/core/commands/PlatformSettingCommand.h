#pragma once

#include <deki-editor/Command.h>
#include "../PlatformSettings.h"
#include "CommandText.h"
#include <deki/LogSystem.h>
#include <functional>
#include <string>
#include <nlohmann/json.hpp>

namespace DekiEditor
{

/// Gives a platform its own value of a project setting, or takes that value
/// away so it has the project's again (PlatformSettings.h).
///
/// It names the platform, the section and the property, and holds no pointer
/// into an instance: the value lives in the platform's file, and whoever
/// shows it reads it again in `onApplied`, which runs after every change.
class PlatformSettingCommand : public Command
{
public:
    /// `after` is the platform's own value from now on and `before` the one
    /// it has now; null is none of its own. `label` is the property's name
    /// as the panel shows it.
    PlatformSettingCommand(std::string projectRoot, std::string platformId, std::string section, std::string property,
                           std::string label, nlohmann::json before, nlohmann::json after,
                           std::function<void()> onApplied)
        : m_ProjectRoot(std::move(projectRoot)),
          m_PlatformId(std::move(platformId)),
          m_Section(std::move(section)),
          m_Property(std::move(property)),
          m_Label(std::move(label)),
          m_Before(std::move(before)),
          m_After(std::move(after)),
          m_OnApplied(std::move(onApplied))
    {
    }

    std::string GetDescription() const override { return CommandText::Format(Tr("Change %s"), Tr(m_Label.c_str())); }

    void Execute() override { Apply(m_After); }

    void Undo() override { Apply(m_Before); }

private:
    void Apply(const nlohmann::json& value)
    {
        std::string why;
        const bool done = value.is_null()
                              ? PlatformSettings::Clear(m_ProjectRoot, m_PlatformId, m_Section, m_Property, why)
                              : PlatformSettings::Set(m_ProjectRoot, m_PlatformId, m_Section, m_Property, value, why);
        if (!done)
        {
            DEKI_LOG_WARNING("%s", why.c_str());
        }
        if (m_OnApplied)
        {
            m_OnApplied();
        }
    }

    std::string m_ProjectRoot;
    std::string m_PlatformId;
    std::string m_Section;
    std::string m_Property;
    std::string m_Label;
    nlohmann::json m_Before;
    nlohmann::json m_After;
    std::function<void()> m_OnApplied;
};

}  // namespace DekiEditor
