#include "ProjectSettingsPanel.h"
#include "../PanelMaximize.h"
#include <deki-editor/EditorTheme.h>
#include <deki-editor/Localization.h>
#include "../EditorApp.h"
#include "../core/Project.h"
#include "../core/PlatformSettings.h"
#include "../services/PackageLifetime.h"
#include <deki-editor/build/PlatformConfig.h>
#include "inspector/InspectorUtils.h"
#include "../core/Commands.h"
#include "../core/commands/PlatformSettingCommand.h"
#include <deki/Scene.h>
#include <deki-editor/CommandHistory.h>
#include <functional>
#include <memory>
#include <deki/Engine.h>
#include <deki/reflection/SettingsRegistry.h>
#include <deki/reflection/Property.h>
#include <deki-editor/AssetPipeline.h>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <cstring>

namespace DekiEditor
{

using InspectorUtils::BeginPropertyRow;

namespace
{
// Shows the DEKI_TOOLTIP text. A copy of PropertyEditorFactory's ShowTooltip,
// so this panel does not depend on the inspector.
void ShowTooltip(const Deki::PropertyInfo& prop)
{
    if (prop.tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        DekiEditor::Tooltip("%s", Tr(prop.tooltip));
    }
}

// True when DEKI_VISIBLE_WHEN lets the property show. Handles the bool,
// mask and threshold cases of InspectorUtils::IsPropertyVisible, which is
// all settings use.
bool IsVisible(const Deki::Component* comp, const Deki::PropertyInfo* props, int propCount,
               const Deki::PropertyInfo& prop)
{
    if (!prop.visibilityProperty)
    {
        return true;
    }
    for (int i = 0; i < propCount; ++i)
    {
        const Deki::PropertyInfo& other = props[i];
        if (!other.name || std::strcmp(other.name, prop.visibilityProperty) != 0)
        {
            continue;
        }
        int32_t controllingValue = 0;
        switch (other.type)
        {
            case Deki::PropertyType::Bool: controllingValue = Deki::GetPropertyValue<bool>(comp, other) ? 1 : 0; break;
            case Deki::PropertyType::Int8: controllingValue = Deki::GetPropertyValue<int8_t>(comp, other); break;
            case Deki::PropertyType::Int16: controllingValue = Deki::GetPropertyValue<int16_t>(comp, other); break;
            case Deki::PropertyType::Int32: controllingValue = Deki::GetPropertyValue<int32_t>(comp, other); break;
            case Deki::PropertyType::UInt8: controllingValue = Deki::GetPropertyValue<uint8_t>(comp, other); break;
            case Deki::PropertyType::UInt16: controllingValue = Deki::GetPropertyValue<uint16_t>(comp, other); break;
            case Deki::PropertyType::UInt32:
                controllingValue = static_cast<int32_t>(Deki::GetPropertyValue<uint32_t>(comp, other));
                break;
            case Deki::PropertyType::Enum:
                switch (other.enumSize)
                {
                    case 1: controllingValue = Deki::GetPropertyValue<uint8_t>(comp, other); break;
                    case 2: controllingValue = Deki::GetPropertyValue<uint16_t>(comp, other); break;
                    default: controllingValue = Deki::GetPropertyValue<int32_t>(comp, other); break;
                }
                break;
            default: return true;
        }
        if (prop.visibilityMask != 0)
        {
            return (prop.visibilityMask & (1u << controllingValue)) != 0;
        }
        return controllingValue >= prop.visibilityMinValue;
    }
    return true;
}

// Draws one settings property in the Inspector's row style. Returns true when
// an edit is finished and should be saved: checkboxes and combos commit on
// click, drag and text widgets when the user lets go, so deki.json is not
// written every frame of a drag. Every edit goes through CommandHistory, so
// settings can be undone. `onChanged` also runs after undo/redo, so the file
// on disk follows the value.
//
// With `undoable` off the edit stays in `comp` and nothing goes to the
// history: the caller saves the value its own way (a device's own value goes
// to that device's file).
bool DrawSettingProperty(Deki::Component* comp, const Deki::PropertyInfo& prop, const std::function<void()>& onChanged,
                         bool undoable = true)
{
    std::string displayName = InspectorUtils::GetDisplayName(prop);
    const char* label = displayName.c_str();
    bool committed = false;

    // Commit a trivially-copyable value: restore the old bytes, then let the
    // command apply the new ones so undo has the real "before".
    auto commitBytes = [&](void* target, size_t size, const void* oldBytes)
    {
        uint8_t newBytes[16];
        std::memcpy(newBytes, target, size);
        if (std::memcmp(newBytes, oldBytes, size) == 0)
        {
            return;
        }
        if (!undoable)
        {
            committed = true;
            return;
        }
        std::memcpy(target, oldBytes, size);
        auto onApply = [onChanged](const void*)
        {
            if (onChanged)
            {
                onChanged();
            }
        };
        CommandHistory::Instance().ExecuteNoMerge(
            std::make_unique<ModifyValueCommand>(target, size, oldBytes, newBytes, displayName, onApply, onApply));
        committed = true;
    };

    switch (prop.type)
    {
        case Deki::PropertyType::Bool:
        {
            bool& v = ::Deki::GetPropertyRef<bool>(comp, prop);
            const bool old = v;
            BeginPropertyRow(label);
            if (DekiEditor::SchematicCheckbox("##value", &v))
            {
                commitBytes(&v, sizeof(v), &old);
            }
            ShowTooltip(prop);
            break;
        }
        case Deki::PropertyType::Int32:
        {
            int32_t& v = ::Deki::GetPropertyRef<int32_t>(comp, prop);
            const int32_t captured = v;
            static int32_t s_Old = 0;
            BeginPropertyRow(label);
            if (prop.useSlider && prop.hasRange)
            {
                ImGui::SliderInt("##value", &v, static_cast<int>(prop.minValue), static_cast<int>(prop.maxValue));
            }
            else if (prop.hasRange)
            {
                DekiEditor::SchematicDragInt("##value", &v, 1.0f, static_cast<int>(prop.minValue),
                                             static_cast<int>(prop.maxValue));
            }
            else
            {
                DekiEditor::SchematicDragInt("##value", &v);
            }
            if (prop.hasRange)
            {
                v = std::clamp(v, static_cast<int>(prop.minValue), static_cast<int>(prop.maxValue));
            }
            if (ImGui::IsItemActivated())
            {
                s_Old = captured;
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                commitBytes(&v, sizeof(v), &s_Old);
            }
            ShowTooltip(prop);
            break;
        }
        case Deki::PropertyType::Float:
        {
            float& v = ::Deki::GetPropertyRef<float>(comp, prop);
            const float captured = v;
            static float s_Old = 0.0f;
            BeginPropertyRow(label);
            if (prop.useSlider && prop.hasRange)
            {
                ImGui::SliderFloat("##value", &v, prop.minValue, prop.maxValue);
            }
            else if (prop.hasRange)
            {
                DekiEditor::SchematicDragFloat("##value", &v, 0.1f, prop.minValue, prop.maxValue);
            }
            else
            {
                DekiEditor::SchematicDragFloat("##value", &v, 0.1f);
            }
            if (prop.hasRange)
            {
                v = std::clamp(v, prop.minValue, prop.maxValue);
            }
            if (ImGui::IsItemActivated())
            {
                s_Old = captured;
            }
            if (ImGui::IsItemDeactivatedAfterEdit())
            {
                commitBytes(&v, sizeof(v), &s_Old);
            }
            ShowTooltip(prop);
            break;
        }
        case Deki::PropertyType::String:
        {
            std::string& v = ::Deki::GetPropertyRef<std::string>(comp, prop);
            const std::string captured = v;
            static std::string s_Old;
            char buf[256];
            std::strncpy(buf, v.c_str(), sizeof(buf) - 1);
            buf[sizeof(buf) - 1] = 0;
            BeginPropertyRow(label);
            if (ImGui::InputText("##value", buf, sizeof(buf)))
            {
                v = buf;  // live preview
            }
            if (ImGui::IsItemActivated())
            {
                s_Old = captured;
            }
            if (ImGui::IsItemDeactivatedAfterEdit() && v != s_Old && !undoable)
            {
                committed = true;
            }
            else if (ImGui::IsItemDeactivatedAfterEdit() && v != s_Old)
            {
                const std::string newValue = v;
                v = s_Old;
                CommandHistory::Instance().ExecuteNoMerge(
                    std::make_unique<ModifyFieldCommand<std::string>>(&v, newValue, displayName, onChanged));
                committed = true;
            }
            ShowTooltip(prop);
            break;
        }
        case Deki::PropertyType::Enum:
        {
            const size_t size = prop.enumSize == 1 ? 1 : prop.enumSize == 2 ? 2 : 4;
            void* target = reinterpret_cast<char*>(comp) + prop.offset;
            uint8_t old[4];
            std::memcpy(old, target, size);
            int currentValue = 0;
            switch (prop.enumSize)
            {
                case 1: currentValue = Deki::GetPropertyValue<uint8_t>(comp, prop); break;
                case 2: currentValue = Deki::GetPropertyValue<uint16_t>(comp, prop); break;
                default: currentValue = Deki::GetPropertyValue<int32_t>(comp, prop); break;
            }
            auto write = [&](int value)
            {
                switch (prop.enumSize)
                {
                    case 1: Deki::SetPropertyValue<uint8_t>(comp, prop, static_cast<uint8_t>(value)); break;
                    case 2: Deki::SetPropertyValue<uint16_t>(comp, prop, static_cast<uint16_t>(value)); break;
                    default: Deki::SetPropertyValue<int32_t>(comp, prop, value); break;
                }
            };
            if (prop.enumValues && prop.enumCount > 0)
            {
                int idx = currentValue;
                if (idx < 0 || idx >= prop.enumCount)
                {
                    idx = 0;
                }
                BeginPropertyRow(label);
                if (DekiEditor::SchematicCombo("##value", &idx, prop.enumValues, prop.enumCount))
                {
                    write(idx);
                    commitBytes(target, size, old);
                }
            }
            else
            {
                int v = currentValue;
                BeginPropertyRow(label);
                DekiEditor::SchematicDragInt("##value", &v);
                if (ImGui::IsItemDeactivatedAfterEdit())
                {
                    write(v);
                    commitBytes(target, size, old);
                }
            }
            ShowTooltip(prop);
            break;
        }
        default:
            BeginPropertyRow(label);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(DekiEditor::Palette::Dim, "%s", Tr("Not editable here"));
            break;
    }
    return committed;
}
}  // namespace

ProjectSettingsPanel::ProjectSettingsPanel(EditorApp* app)
    : m_App(app)
{
    // A device's sections are instances of package types: they go before
    // their packages do, and are read again when next drawn.
    PackageLifetime::OnBeforeUnload(this,
                                    [this]()
                                    {
                                        FreeDeviceSections();
                                        m_DeviceStale = true;
                                    });
}

ProjectSettingsPanel::~ProjectSettingsPanel()
{
    PackageLifetime::Forget(this);
    FreeDeviceSections();
}

void ProjectSettingsPanel::RefreshScans(Project* project)
{
    namespace fs = std::filesystem;
    auto* pipeline = DekiEditor::AssetPipeline::Instance();
    const size_t assetCount = pipeline ? pipeline->GetAllAssets().size() : 0;
    m_ScanAge += ImGui::GetIO().DeltaTime;
    if (assetCount == m_ScannedAssetCount && m_ScanAge < 2.0f)
    {
        return;
    }
    m_ScannedAssetCount = assetCount;
    m_ScanAge = 0.0f;

    m_SceneFiles.clear();
    m_SceneFiles.push_back(TrMark("(None)"));
    m_PipelineFiles.clear();
    m_PipelineGuids.clear();
    m_PipelineFiles.push_back(TrMark("(None)"));
    m_PipelineGuids.push_back("");

    const std::string assetsPath = project->GetAssetsPath();
    if (assetsPath.empty() || !fs::exists(assetsPath))
    {
        return;
    }
    const std::string projectPath = project->GetPath();

    for (const auto& entry : fs::recursive_directory_iterator(assetsPath))
    {
        if (!entry.is_regular_file())
        {
            continue;
        }
        const fs::path ext = entry.path().extension();
        if (ext == ".scene")
        {
            m_SceneFiles.push_back(fs::relative(entry.path(), assetsPath).generic_string());
        }
        else if (ext == ".asset" && pipeline)
        {
            try
            {
                std::ifstream f(entry.path());
                nlohmann::json j;
                f >> j;
                if (j.value("type", "") != "RenderPipeline")
                {
                    continue;
                }
            }
            catch (...)
            {
                continue;
            }
            m_PipelineFiles.push_back(fs::relative(entry.path(), assetsPath).generic_string());
            std::string lookupPath = fs::relative(entry.path(), projectPath).string();
            for (char& c : lookupPath)
            {
                if (c == '\\')
                {
                    c = '/';
                }
            }
            const auto* info = pipeline->GetAssetInfo(lookupPath);
            m_PipelineGuids.push_back(info ? info->guid : "");
        }
    }
}

void ProjectSettingsPanel::RefreshPlatformValues(Project* project)
{
    m_PlatformValuesAge += ImGui::GetIO().DeltaTime;
    if (m_PlatformValuesAge < 2.0f)
    {
        return;
    }
    m_PlatformValuesAge = 0.0f;
    m_PlatformValues.clear();
    m_Devices.clear();
    for (const auto& [id, name] : PlatformRegistry::Instance().GetPlatformDisplayList())
    {
        // Only a platform the project has can hold values of its own.
        std::error_code ec;
        if (std::filesystem::is_directory(std::filesystem::path(project->GetPath()) / "platforms" / id, ec))
        {
            m_Devices.emplace_back(id, name);
        }
        for (const auto& info : Deki::SettingsRegistry::Instance().GetAll())
        {
            if (!info.sectionName)
            {
                continue;
            }
            const nlohmann::json own = PlatformSettings::Values(project->GetPath(), id, info.sectionName);
            std::string line;
            for (const auto& [property, value] : own.items())
            {
                line += (line.empty() ? name + ": " : ", ") + property + " = " +
                        (value.is_string() ? value.get<std::string>() : value.dump());
            }
            if (!line.empty())
            {
                m_PlatformValues[info.sectionName].push_back(line);
            }
        }
    }
}

void ProjectSettingsPanel::FreeDeviceSections()
{
    for (Deki::Component* section : m_DeviceSections)
    {
        delete section;
    }
    m_DeviceSections.clear();
    m_DeviceOwn.clear();
}

void ProjectSettingsPanel::RefreshDeviceSections(Project* project)
{
    // Not while a field is held: its drag edits the instance it would lose.
    const bool due = m_DeviceStale || (m_PlatformValuesAge == 0.0f && !ImGui::IsAnyItemActive());
    if (!due)
    {
        return;
    }
    m_DeviceStale = false;
    FreeDeviceSections();
    if (m_ValuesFor.empty())
    {
        return;
    }
    for (const auto& info : Deki::SettingsRegistry::Instance().GetAll())
    {
        const char* section = info.sectionName ? info.sectionName : "";
        m_DeviceSections.push_back(PlatformSettings::SectionCopy(project->GetPath(), m_ValuesFor, section));
        m_DeviceOwn.push_back(PlatformSettings::Values(project->GetPath(), m_ValuesFor, section));
    }
}

void ProjectSettingsPanel::SetDeviceValue(Project* project, const char* section, const Deki::PropertyInfo& prop,
                                          const nlohmann::json& before, const nlohmann::json& after)
{
    // Also after undo and redo: the sections and the lists read the files again.
    const std::function<void()> onApplied = [this]()
    {
        m_DeviceStale = true;
        m_PlatformValuesAge = 1.0e9f;
    };
    CommandHistory::Instance().ExecuteNoMerge(
        std::make_unique<PlatformSettingCommand>(project->GetPath(), m_ValuesFor, section, prop.name,
                                                 InspectorUtils::GetDisplayName(prop), before, after, onApplied));
}

void ProjectSettingsPanel::DrawValuesFor()
{
    // A device that left the project takes its choice with it.
    int chosen = 0;
    std::vector<const char*> names = { Tr("The Project") };
    for (size_t i = 0; i < m_Devices.size(); ++i)
    {
        names.push_back(m_Devices[i].second.c_str());
        if (m_Devices[i].first == m_ValuesFor)
        {
            chosen = static_cast<int>(i) + 1;
        }
    }
    if (chosen == 0 && !m_ValuesFor.empty())
    {
        m_ValuesFor.clear();
        m_DeviceStale = true;
    }
    if (m_Devices.empty() || !DekiEditor::SchematicSectionBegin("Devices"))
    {
        return;
    }
    DekiEditor::BeginPropertyContext();
    InspectorUtils::SetNextRowTooltip(
        "Whose values the sections below show and change. The project's are for every device. A device's are its "
        "own: its builds read the project's settings with these laid over them.");
    BeginPropertyRow("Values For");
    if (DekiEditor::SchematicCombo("##values_for", &chosen, names.data(), static_cast<int>(names.size())))
    {
        m_ValuesFor = chosen == 0 ? std::string() : m_Devices[static_cast<size_t>(chosen) - 1].first;
        m_DeviceStale = true;
    }
    DekiEditor::EndPropertyContext();
    if (!m_ValuesFor.empty())
    {
        ImGui::SetCursorPosX(DekiEditor::SectionAlignedCursorX());
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
        ImGui::TextWrapped("%s", Tr("A value changed here is this device's own, marked with a bar. The rest are the "
                                    "project's. Right-click a marked value's name to give it the project's again."));
        ImGui::PopStyleColor();
    }
    DekiEditor::SchematicSectionEnd();
}

void ProjectSettingsPanel::DrawProjectSection(Project* project)
{
    if (!DekiEditor::SchematicSectionBegin("Project"))
    {
        return;
    }

    DekiEditor::BeginPropertyContext();

    // Typed into a buffer of its own and applied when the field is left, so a
    // name is never saved half typed, and one that cannot be used is said
    // beside the field instead of saved. A rename from elsewhere (the
    // set_project_name tool) refills it.
    if (m_NameShownFor != project->GetName())
    {
        m_NameShownFor = project->GetName();
        m_NameBuffer = project->GetName();
        m_NameProblem.clear();
    }
    char buf[128];
    std::strncpy(buf, m_NameBuffer.c_str(), sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    InspectorUtils::SetNextRowTooltip(
        "The name the editor and the builds show: a Miyoo app is labelled and named by it. The project's folder "
        "keeps its name.");
    BeginPropertyRow("Name");
    if (ImGui::InputText("##project_name", buf, sizeof(buf)))
    {
        m_NameBuffer = buf;
    }
    if (ImGui::IsItemDeactivatedAfterEdit() && m_NameBuffer != project->GetName())
    {
        std::string why;
        if (!project->SetName(m_NameBuffer, why))
        {
            m_NameProblem = why;
        }
    }
    if (!m_NameProblem.empty())
    {
        BeginPropertyRow("");
        ImGui::TextColored(DekiEditor::Palette::Amber, "%s", Tr(m_NameProblem.c_str()));
    }

    DekiEditor::EndPropertyContext();
    DekiEditor::SchematicSectionEnd();
}

void ProjectSettingsPanel::DrawStartupSceneSection(Project* project)
{
    // Laid out like an Inspector section, since it is a list of properties too.
    if (!DekiEditor::SchematicSectionBegin("Startup"))
    {
        return;
    }

    DekiEditor::BeginPropertyContext();

    RefreshScans(project);
    std::vector<std::string>& sceneFiles = m_SceneFiles;

    int currentIndex = 0;
    std::string currentScene = project->GetStartupScene();
    for (size_t i = 1; i < sceneFiles.size(); i++)
    {
        if (sceneFiles[i] == currentScene)
        {
            currentIndex = static_cast<int>(i);
            break;
        }
    }

    std::vector<const char*> names;
    for (const std::string& f : sceneFiles)
    {
        names.push_back(f.c_str());
    }

    InspectorUtils::SetNextRowTooltip("The scene the game opens with.");
    BeginPropertyRow("Startup Scene");
    if (DekiEditor::SchematicCombo("##startup_scene", &currentIndex, names.data(), static_cast<int>(names.size())))
    {
        if (currentIndex == 0)
        {
            project->SetStartupScene("");
        }
        else
        {
            project->SetStartupScene(sceneFiles[currentIndex]);
        }
        project->Save();
    }
    if (currentIndex == 0)
    {
        BeginPropertyRow("");
        ImGui::TextColored(DekiEditor::Palette::Amber, "%s", Tr("The game has no scene to open."));
    }

    DekiEditor::EndPropertyContext();
    DekiEditor::SchematicSectionEnd();
}

void ProjectSettingsPanel::DrawRenderPipelineSection(Project* project)
{
    if (!DekiEditor::SchematicSectionBegin("Render Pipeline"))
    {
        return;
    }

    DekiEditor::BeginPropertyContext();

    RefreshScans(project);
    std::vector<std::string>& pipelineFiles = m_PipelineFiles;
    std::vector<std::string>& pipelineGuids = m_PipelineGuids;

    // A pipeline the scan does not know (moved, or not imported yet) is still
    // the project's choice, so it is listed rather than shown as none.
    std::vector<std::string> files = pipelineFiles;
    std::vector<std::string> guids = pipelineGuids;
    int currentPipelineIndex = 0;
    const std::string currentGuid = project->GetRenderPipelineGuid();
    if (!currentGuid.empty())
    {
        const auto it = std::find(guids.begin() + 1, guids.end(), currentGuid);
        if (it != guids.end())
        {
            currentPipelineIndex = static_cast<int>(it - guids.begin());
        }
        else
        {
            files.push_back(TrMark("(Unknown pipeline)"));
            guids.push_back(currentGuid);
            currentPipelineIndex = static_cast<int>(files.size()) - 1;
        }
    }

    std::vector<const char*> names;
    for (const std::string& f : files)
    {
        names.push_back(f.c_str());
    }

    InspectorUtils::SetNextRowTooltip("The renderer and passes device builds draw with.");
    BeginPropertyRow("Pipeline");
    if (DekiEditor::SchematicCombo("##pipeline", &currentPipelineIndex, names.data(), static_cast<int>(names.size())))
    {
        project->SetRenderPipelineGuid(guids[currentPipelineIndex]);
        project->Save();
    }
    if (currentPipelineIndex == 0)
    {
        BeginPropertyRow("");
        ImGui::TextColored(DekiEditor::Palette::Amber, "%s", Tr("Nothing is drawn on the device without one."));
    }

    DekiEditor::EndPropertyContext();
    DekiEditor::SchematicSectionEnd();
}

void ProjectSettingsPanel::Draw()
{
    if (!isOpen)
    {
        return;
    }

    DekiEditor::FirstUseWindowPlacement(420, 400);

    if (ImGui::Begin(TrLabel("PROJECT SETTINGS###Project Settings"), &isOpen,
                     DekiEditor::MaximizedWindowFlags("PROJECT SETTINGS###Project Settings")))
    {
        Project* project = m_App->GetProject();
        if (!project)
        {
            ImGui::TextDisabled("%s", Tr("No project loaded"));
            ImGui::End();
            return;
        }

        // The name lives in deki.json, and the next two pick assets through the
        // editor-only AssetPipeline, so they are written here rather than
        // registered as settings.
        DrawProjectSection(project);
        ImGui::Spacing();
        DrawStartupSceneSection(project);
        ImGui::Spacing();
        DrawRenderPipelineSection(project);
        ImGui::Spacing();

        RefreshPlatformValues(project);
        DrawValuesFor();
        RefreshDeviceSections(project);
        if (!m_Devices.empty())
        {
            ImGui::Spacing();
        }

        // Every settings type packages register, drawn from its reflection
        // data. Tooltips, ranges and visibility come from Deki::PropertyInfo,
        // as in the Inspector. With a device chosen (Values For) they are
        // that device's values, and an edit gives it a value of its own.
        const auto& sections = Deki::SettingsRegistry::Instance().GetAll();
        const bool ofDevice = !m_ValuesFor.empty() && m_DeviceSections.size() == sections.size();
        for (size_t s = 0; s < sections.size(); ++s)
        {
            const auto& info = sections[s];
            Deki::Component* shown = ofDevice ? m_DeviceSections[s] : info.instance;
            if (!shown)
            {
                continue;
            }
            // The section reads as its package translates it.
            const Localization::ScopedPackage packageText(info.meta ? info.meta->package : nullptr);
            if (DekiEditor::SchematicSectionBegin(info.sectionName))
            {
                DekiEditor::BeginPropertyContext();
                ImGui::PushID(info.sectionName);
                bool sectionCommitted = false;
                // Also run after undo/redo, so the file follows the value.
                const std::function<void()> onChanged = [project]()
                {
                    project->Save();
                    DekiEditor::ApplySettingsToGlobalCache();
                };
                for (int i = 0; i < info.meta->propertyCount; ++i)
                {
                    const Deki::PropertyInfo& prop = info.meta->properties[i];
                    if (!IsVisible(shown, info.meta->properties, info.meta->propertyCount, prop))
                    {
                        continue;
                    }
                    ImGui::PushID(prop.name);
                    if (!ofDevice)
                    {
                        if (DrawSettingProperty(shown, prop, onChanged))
                        {
                            sectionCommitted = true;
                        }
                        ImGui::PopID();
                        continue;
                    }
                    // The device's own values carry the gutter's bar, and
                    // their row menu gives the project's value back.
                    const auto own = m_DeviceOwn[s].find(prop.name);
                    const bool isOwn = own != m_DeviceOwn[s].end();
                    const nlohmann::json before = isOwn ? *own : nlohmann::json();
                    InspectorUtils::TakeRowMenuClick();  // one left by a row that has no menu
                    InspectorUtils::SetNextRowUnsaved(isOwn);
                    if (DrawSettingProperty(shown, prop, onChanged, false))
                    {
                        SetDeviceValue(project, info.sectionName, prop, before,
                                       Deki::Scene::PropertyToJson(shown, prop));
                    }
                    InspectorUtils::SetNextRowUnsaved(false);
                    if (InspectorUtils::TakeRowMenuClick() && isOwn)
                    {
                        ImGui::OpenPopup("##rowmenu");
                    }
                    PushContextMenuPopupStyle();
                    if (ImGui::BeginPopup("##rowmenu"))
                    {
                        PushContextMenuItemStyle();
                        if (ImGui::MenuItem(TrLabel("Use the Project's Value")))
                        {
                            SetDeviceValue(project, info.sectionName, prop, before, nlohmann::json());
                        }
                        ImGui::PopStyleVar();  // ItemSpacing (PushContextMenuItemStyle)
                        ImGui::EndPopup();
                    }
                    ImGui::PopStyleVar();  // WindowPadding (PushContextMenuPopupStyle)
                    ImGui::PopID();
                }
                ImGui::PopID();
                DekiEditor::EndPropertyContext();
                // The platforms that have their own value of something here.
                const auto own = m_PlatformValues.find(info.sectionName);
                if (!ofDevice && own != m_PlatformValues.end())
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
                    for (const std::string& line : own->second)
                    {
                        ImGui::TextWrapped("%s", line.c_str());
                    }
                    ImGui::PopStyleColor();
                }
                if (sectionCommitted)
                {
                    project->Save();
                    DekiEditor::ApplySettingsToGlobalCache();
                }
                DekiEditor::SchematicSectionEnd();
            }
            ImGui::Spacing();
        }
    }
    ImGui::End();
}

}  // namespace DekiEditor
