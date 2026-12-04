#pragma once

#include "IPanel.h"
#include <cstddef>
#include <map>
#include <vector>
#include <string>

namespace DekiEditor
{

class EditorApp;
class Project;

class ProjectSettingsPanel : public IPanel
{
public:
    const char* Id() const override { return "ProjectSettings"; }
    bool PersistOpenState() const override { return false; }
    ProjectSettingsPanel(EditorApp* app);
    ~ProjectSettingsPanel() = default;

    void Draw();

private:
    void DrawProjectSection(Project* project);
    void DrawStartupSceneSection(Project* project);
    void DrawRenderPipelineSection(Project* project);

    // Lists the scenes and render pipelines in the assets tree for the two
    // pickers. Walking the tree and parsing every .asset is slow, so the lists
    // are rebuilt only when the asset count changes or every two seconds.
    void RefreshScans(Project* project);
    std::vector<std::string> m_SceneFiles;
    std::vector<std::string> m_PipelineFiles;
    std::vector<std::string> m_PipelineGuids;
    size_t m_ScannedAssetCount = static_cast<size_t>(-1);
    float m_ScanAge = 1.0e9f;

    // What each platform changes in each settings section, a line for each
    // platform ("RG40XX H: relief = false"), from the platforms' own files
    // (PlatformSettings.h). Read again every two seconds.
    void RefreshPlatformValues(Project* project);
    std::map<std::string, std::vector<std::string>> m_PlatformValues;  // by section
    float m_PlatformValuesAge = 1.0e9f;

    // The Name field: what is typed, the project name it was filled from, and
    // why the last name typed was refused.
    std::string m_NameBuffer;
    std::string m_NameShownFor;
    std::string m_NameProblem;

    EditorApp* m_App;
};

}  // namespace DekiEditor
