#include "BuildPanel.h"
#include <deki-editor/build/PlatformTemplates.h>
#include <deki-editor/Paths.h>
#include "../PanelMaximize.h"
#include <deki-editor/EditorTheme.h>
#include <deki-editor/Motion.h>
#include <cfloat>
#include <deki-editor/IconsTabler.h>
#include <deki-editor/EditorUI.h>
#include <deki-editor/Localization.h>
#include "inspector/InspectorUtils.h"
#include "ActivityPanel.h"
#include "EditorApp.h"
#include <deki-editor/build/PlatformConfig.h>
#include "panels/PlatformManagerPanel.h"
#include <deki-editor/build/BuilderRegistry.h>
#include <deki-editor/build/TargetBuilder.h>
#include "services/AssetExporter.h"
#include "services/BuildHelp.h"
#include "services/BuildProblems.h"
#include "widgets/Toast.h"
#include <deki-editor/EditorPaths.h>
#include "services/FirmwareBuildService.h"
#include <deki-editor/FeatureResolver.h>
#include <deki/ScreenScale.h>
#include "imgui.h"
#include <algorithm>
#include <memory>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#endif

namespace DekiEditor
{

namespace
{
using InspectorUtils::BeginPropertyRow;

// A square icon button for a property row (add, edit, delete beside a
// dropdown). No frame at rest; on hover a faint fill and a brighter icon.
// Red when it removes something.
bool RowIconButton(const char* id, const char* icon, const char* tooltip, bool enabled = true, bool destructive = false)
{
    const float size = ImGui::GetFrameHeight();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(size, size));
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    ImGui::EndDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered && enabled)
    {
        dl->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), IM_COL32(255, 255, 255, 10));
    }
    ImVec4 col = destructive ? Palette::Red : (hovered ? Palette::Fg : Palette::Dim);
    if (!enabled)
    {
        col = Palette::Dim2;
    }
    const ImVec2 ts = ImGui::CalcTextSize(icon);
    dl->AddText(ImVec2(pos.x + (size - ts.x) * 0.5f, pos.y + (size - ts.y) * 0.5f), ImGui::GetColorU32(col), icon);
    if (hovered && tooltip)
    {
        DekiEditor::Tooltip("%s", tooltip);
    }
    return clicked && enabled;
}
}  // namespace

namespace
{

// The verbs the bundled backends return from GetDeployLabel(), alone and
// after "Build & ", marked so the translation table has them. The toolbar
// shows them through Tr().
[[maybe_unused]] constexpr const char* kDeployVerbs[] = {
    TrMark("Deploy"),         TrMark("Flash"),         TrMark("Run"),         TrMark("Install"),
    TrMark("Build & Deploy"), TrMark("Build & Flash"), TrMark("Build & Run"), TrMark("Build & Install"),
};

// "Build & <verb>" in the editor's language. Each bundled verb has an entry of
// its own, since a sentence reads better translated whole; any other verb is
// put into the general pattern.
std::string BuildAndDeployLabel(const char* verb)
{
    const std::string english = std::string("Build & ") + verb;
    const char* whole = Tr(english.c_str());
    if (whole != english.c_str())
    {
        return whole;
    }
    char buf[128];
    snprintf(buf, sizeof(buf), Tr("Build & %s"), Tr(verb));
    return buf;
}

// `format`, already translated, with one string filled in.
std::string Format(const char* format, const std::string& value)
{
    char buf[512];
    snprintf(buf, sizeof(buf), format, value.c_str());
    return buf;
}

std::string JoinNames(const std::vector<std::string>& names)
{
    std::string joined;
    for (const std::string& name : names)
    {
        joined += (joined.empty() ? "" : ", ") + name;
    }
    return joined;
}

}  // namespace

BuildPanel::BuildPanel(EditorApp* app)
    : m_App(app),
      m_PlatformEditor(app)
{
    // Load the builders; safe to call more than once.
    BuilderRegistry::Instance().EnsureLoaded();

    auto platforms = PlatformRegistry::Instance().GetAvailablePlatforms();
    if (!platforms.empty())
    {
        m_SelectedPlatform = platforms[0];
    }

    // A saved platform is written to the project and selected.
    m_PlatformEditor.SetOnPlatformSaved(
        [this](const PlatformConfig& config, bool isNew)
        {
            auto* project = m_App->GetProject();
            if (project)
            {
                std::string platformsDir = GetPlatformsDirectory(project->GetPath());
                PlatformRegistry::Instance().SavePlatformToFile(config, platformsDir);

                m_SelectedPlatform = config.id;
                project->SetActivePlatformId(config.id);
                project->Save();
                m_App->ApplyEditorTarget();

                RegenerateBuildFiles(config);
            }
        });
}

void BuildPanel::RegenerateBuildFiles(const PlatformConfig& config)
{
    auto* project = m_App ? m_App->GetProject() : nullptr;
    ITargetBuilder* builder = GetActiveBuilder();
    if (!project || !builder)
    {
        return;
    }

    std::vector<std::string> packageDefines;
    if (auto* pkgPanel = m_App->GetPackageManagerPanel())
    {
        pkgPanel->ScanProjectForPackageUsage();
        packageDefines = pkgPanel->GetRequiredBuildDefines();
    }

    builder->GenerateBuildFiles(project->GetPath(), config, packageDefines);
}

BuildPanel::~BuildPanel()
{
}

void BuildPanel::Draw()
{
    if (!isOpen)
    {
        return;
    }

    DekiEditor::FirstUseWindowPlacement(500, 400);

    if (!ImGui::Begin(TrLabel("BUILD###Build"), &isOpen, DekiEditor::MaximizedWindowFlags("BUILD###Build")))
    {
        ImGui::End();
        return;
    }

    // Deploy queued by a finished build. It must start on the main thread.
    if (m_PendingDeploy)
    {
        m_PendingDeploy = false;
        StartDeploy();
    }

    DrawToolbar();

    // A thin accent bar under the toolbar while a build or deploy runs; the
    // Activity panel has the log.
    if (m_IsBuilding || m_IsUploading)
    {
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, Palette::Accent);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, Palette::Line);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
        ImGui::ProgressBar(Motion::Progress(ImGui::GetID("##buildprogress"), m_BuildProgress),
                           ImVec2(-FLT_MIN, 3.0f * ImGui::GetStyle().FontScaleDpi), "");
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    // The sections scroll under the toolbar, which stays put.
    ImGui::BeginChild("##buildsections", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);

    if (SchematicSectionBegin("Target"))
    {
        BeginPropertyContext();
        DrawPlatformSelector();
        DrawDeployTarget();
        DrawPlatformOrigin();
        EndPropertyContext();
        SchematicSectionEnd();
    }

    if (SchematicSectionBegin("Toolchain"))
    {
        BeginPropertyContext();
        DrawToolchainStatusSummary();
        EndPropertyContext();
        SchematicSectionEnd();
    }

    if (SchematicSectionBegin("Platform"))
    {
        BeginPropertyContext();
        DrawPlatformDetails();
        EndPropertyContext();
        SchematicSectionEnd();
    }

    if (m_App->GetProject() && SchematicSectionBegin("Stripping"))
    {
        BeginPropertyContext();
        DrawStripping();
        EndPropertyContext();
        SchematicSectionEnd();
    }

    if (SchematicSectionBegin("Options"))
    {
        BeginPropertyContext();
        InspectorUtils::SetNextRowTooltip("Keep the DEKI_LOG_* macros in the firmware. Off for release builds, "
                                          "which are smaller without them.");
        BeginPropertyRow("Logging");
        SchematicCheckbox("##logging", &m_EnableLogging);

        InspectorUtils::SetNextRowTooltip("Verbose engine-internal logs (DEKI_LOG_INTERNAL), for debugging the "
                                          "engine itself.");
        BeginPropertyRow("Internal Logging");
        SchematicCheckbox("##internallogging", &m_EnableInternalLogging);

        InspectorUtils::SetNextRowTooltip("Keeps the tools that look inside the game from the editor: the Frame "
                                          "Debugger can take a frame on the device and pause it there. Off for "
                                          "a release.");
        BeginPropertyRow("Development Build");
        SchematicCheckbox("##development", &m_Development);

        // Only for a backend that has a simulator (QEMU for ESP32).
        if (ITargetBuilder* simBuilder = GetActiveBuilder(); simBuilder && simBuilder->SupportsSimulation())
        {
            InspectorUtils::SetNextRowTooltip("Build this board's firmware for the simulator instead of the board, "
                                              "and run it there. The board's boot scene and its own build are "
                                              "not touched.");
            char label[128];
            snprintf(label, sizeof(label), Tr("Simulate in %s"), simBuilder->GetSimulatorName());
            BeginPropertyRow(label);
            SchematicCheckbox("##simulate", &m_Simulate);
        }
        EndPropertyContext();
        SchematicSectionEnd();
    }

    ImGui::EndChild();

    m_PlatformEditor.Draw();

    // Delete confirmation.
    if (m_ShowDeleteConfirm)
    {
        ImGui::OpenPopup(TrLabel("Delete Platform?"));
        m_ShowDeleteConfirm = false;
    }

    if (BeginSchematicModal(TrLabel("Delete Platform?"), 420.0f))
    {
        ImGui::TextWrapped(Tr("Delete the platform '%s'?"), m_PlatformToDelete.c_str());
        if (m_PlatformToDelete == m_OriginFor && m_Origin.packageInstalled)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
            ImGui::TextWrapped(Tr("Package '%s' still offers it, so it stays in the list and choosing it again "
                                  "copies the package's version in."),
                               m_Origin.packageId.c_str());
            ImGui::PopStyleColor();
        }

        const int button = SchematicDialogButtons({ { TrMark("Cancel") }, { TrMark("Delete"), DialogButton::Danger } });
        if (button == 1)
        {
            auto* project = m_App->GetProject();
            if (project)
            {
                std::string platformsDir = GetPlatformsDirectory(project->GetPath());
                PlatformRegistry::Instance().DeletePlatform(m_PlatformToDelete, platformsDir);

                // A platform a package offers comes back into the list.
                ReloadProjectPlatforms(project->GetPath());

                // Select another platform, if any.
                auto platforms = PlatformRegistry::Instance().GetAvailablePlatforms();
                if (!platforms.empty())
                {
                    m_SelectedPlatform = platforms[0];
                }
                else
                {
                    m_SelectedPlatform.clear();
                }
            }
            m_PlatformToDelete.clear();
            ImGui::CloseCurrentPopup();
        }
        else if (button == 0)
        {
            m_PlatformToDelete.clear();
            ImGui::CloseCurrentPopup();
        }

        EndSchematicModal();
    }

    // Restore confirmation.
    if (m_ShowRestoreConfirm)
    {
        ImGui::OpenPopup(TrLabel("Restore Platform?"));
        m_ShowRestoreConfirm = false;
    }

    if (BeginSchematicModal(TrLabel("Restore Platform?"), 420.0f))
    {
        ImGui::TextWrapped(Tr("Replace the platform '%s' with the version from package '%s'?"), m_OriginFor.c_str(),
                           m_Origin.packageId.c_str());
        if (m_Origin.modified)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
            ImGui::TextWrapped(Tr("Your changes are lost: %s"), JoinNames(m_Origin.modifiedItems).c_str());
            ImGui::PopStyleColor();
        }

        const int button = SchematicDialogButtons(
            { { TrMark("Cancel") },
              { TrMark("Restore"), m_Origin.modified ? DialogButton::Danger : DialogButton::Primary } });
        if (button == 1)
        {
            if (auto* project = m_App->GetProject())
            {
                const PlatformSyncResult result = RestorePlatformFromPackage(project->GetPath(), m_OriginFor);
                if (!result.ok)
                {
                    ActivityPanel::LogError("Build", result.error);
                    m_OriginNotice = result.error;
                }
                else
                {
                    m_OriginNotice = Format(Tr("Restored from %s."), m_Origin.packageId);
                    if (const PlatformConfig* config = PlatformRegistry::Instance().GetPlatform(m_OriginFor))
                    {
                        RegenerateBuildFiles(*config);
                    }
                }
            }
            ImGui::CloseCurrentPopup();
        }
        else if (button == 0)
        {
            ImGui::CloseCurrentPopup();
        }

        EndSchematicModal();
    }

    ImGui::End();
}

void BuildPanel::DrawToolbar()
{
    ITargetBuilder* builder = GetActiveBuilder();
    const bool isBusy = (builder && builder->IsBuilding());

    // Deploy, in the active backend's own words: its verb on the button, its
    // targets in the selector (DrawDeployTarget). A backend with no deploy
    // step gets no button.
    ITargetBuilder* const activeBuilder = GetActiveBuilder();
    if (activeBuilder != m_DeployTargetsOwner)
    {
        RefreshDeployTargets();
    }

    // Simulating changes what deploy does (run in the simulator instead of
    // flashing a port), so tell the builder before reading its verb and targets.
    if (activeBuilder != nullptr)
    {
        const bool simulate = m_Simulate && activeBuilder->SupportsSimulation();
        BuildOptions current = activeBuilder->GetBuildOptions();
        if (current.simulate != simulate && !activeBuilder->IsBuilding())
        {
            current.simulate = simulate;
            activeBuilder->SetBuildOptions(current);
            RefreshDeployTargets();
        }
    }

    auto& ui = EditorUI::Get();
    ui.BeginToolbar();

    if (ui.ToolbarButton(Tr("Build"), !isBusy))
    {
        m_DeployAfterBuild = false;
        StartBuild();
    }

    if (activeBuilder != nullptr && activeBuilder->SupportsDeploy())
    {
        // The backend's verb is English ("Flash", "Run"); the buttons show it
        // in the editor's language.
        const char* verb = activeBuilder->GetDeployLabel();
        if (ui.ToolbarButton(Tr(verb), !isBusy))
        {
            StartDeploy();
        }
        if (ui.ToolbarButton(BuildAndDeployLabel(verb).c_str(), !isBusy))
        {
            m_DeployAfterBuild = true;
            StartBuild();
        }
        // Shown even when nothing is listed: the user plugs a device in and
        // then looks again.
        if (ui.ToolbarIconButton("##refreshtargets", ICON_TI_REFRESH, Tr("Look for devices again"), !isBusy))
        {
            RefreshDeployTargets();
        }
    }

    if (ui.ToolbarIconButton("##clean", ICON_TI_ERASER, Tr("Clean: delete this platform's build output"), !isBusy))
    {
        if (builder && m_App->GetProject())
        {
            ActivityPanel::Log("Clean", "Cleaning build...");
            ActivityPanel::SetCancelCallback("Clean", [builder]() { builder->Cancel(); });
            builder->Clean(
                m_App->GetProject()->GetPath(),
                [](const std::string& line, bool isError)
                {
                    if (isError)
                    {
                        ActivityPanel::LogError("Clean", line);
                    }
                    else
                    {
                        ActivityPanel::Log("Clean", line);
                    }
                },
                [](const BuildProgress& progress)
                {
                    if (progress.state == BuildState::Completed)
                    {
                        ActivityPanel::CompleteProcess("Clean");
                    }
                    else if (progress.state == BuildState::Failed)
                    {
                        ActivityPanel::FailProcess("Clean", progress.error);
                    }
                });
        }
    }

    ui.EndToolbar();
}

// Where a deploy goes (a port, a device) when the backend offers a choice.
// A backend with none, like the desktop, shows no row. The toolbar's refresh
// button looks again.
void BuildPanel::DrawDeployTarget()
{
    ITargetBuilder* const builder = GetActiveBuilder();
    if (builder == nullptr || !builder->SupportsDeploy() || m_DeployTargets.empty())
    {
        return;
    }

    std::vector<const char*> labels;
    int current = 0;
    for (size_t i = 0; i < m_DeployTargets.size(); ++i)
    {
        const DeployTarget& t = m_DeployTargets[i];
        labels.push_back(t.label.empty() ? t.id.c_str() : t.label.c_str());
        if (t.id == m_SelectedDeployTarget)
        {
            current = static_cast<int>(i);
        }
    }
    BeginPropertyRow("Deploy To");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (SchematicCombo("##deploytarget", &current, labels.data(), static_cast<int>(labels.size())))
    {
        m_SelectedDeployTarget = m_DeployTargets[current].id;
    }
}

namespace
{

// What a device build or a deploy printed, kept to explain a failure: the
// compiler's first problem, and the output's start and end (the first error
// is near the start, the reason a link or an upload failed at the end).
struct BuildProblemLog
{
    std::mutex mutex;
    std::string first;
    int count = 0;
    std::string output;

    void Keep(const std::string& line)
    {
        static constexpr size_t kHead = 96 * 1024;
        static constexpr size_t kTail = 96 * 1024;
        if (output.size() > kHead + kTail * 2)
        {
            output.erase(kHead, output.size() - kHead - kTail);
        }
        output += line;
        output += '\n';
    }
};

// A failed device build or deploy, said in plain words: in the Activity
// panel, where its output is, and in a notice unless it is an error in the
// project's own code. `fallback` is what the builder itself gave as the
// reason, used when there is nothing better to say.
void ReportFailure(const std::string& process, BuildKind kind, const std::string& projectPath,
                   const std::string& output, const std::string& fallback)
{
    BuildPlace place{ projectPath, EditorPaths::GetExecutableDir() };
    // A board's own tools are not the editor's: nothing says they read a
    // folder name in any language, so the folder check stays on.
    place.kind = kind;
    const BuildHelp help = ExplainBuildFailure(output, place);
    if (help.Empty())
    {
        ActivityPanel::FailProcess(process, fallback);
        return;
    }
    ActivityPanel::LogError(process, help.ShownLine());
    ActivityPanel::FailProcess(process, help.whatShown.empty() ? help.what : help.whatShown);
    if (!help.ownCode)
    {
        char title[96];
        snprintf(title, sizeof(title), Tr("%s failed"), process.c_str());
        Toast::Push(Toast::Level::Error, kind == BuildKind::Deploy ? title : Tr("The build failed"), help.ShownLine(),
                    30.0f);
    }
}

}  // namespace

void BuildPanel::StartBuild()
{
    if (!m_App->GetProject())
    {
        ActivityPanel::LogError("Build", "No project loaded!");
        ActivityPanel::FailProcess("Build", "No project loaded");
        m_DeployAfterBuild = false;
        return;
    }

    ITargetBuilder* builder = GetActiveBuilder();
    const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_SelectedPlatform);

    // GetActiveBuilder() resolves the builder through the platform, so a null
    // builder and a null platform are the same failure.
    if (!builder || !platform)
    {
        ActivityPanel::LogError("Build", Tr("The required package is not installed"));
        ActivityPanel::FailProcess("Build", Tr("The required package is not installed"));
        m_DeployAfterBuild = false;
        return;
    }

    // The same check PrepareBuild makes, made here to say it in the editor's
    // language and as a notice.
    if (const BuildHelp place =
            CheckDevicePlace(m_App->GetProject()->GetPath(), builder->GetName(), builder->BuildsInAnyFolder(),
                             { EditorPaths::GetToolchainsDir(), EditorPaths::GetExecutableDir() });
        !place.Empty())
    {
        ActivityPanel::LogError("Build", place.ShownLine());
        ActivityPanel::FailProcess("Build", place.whatShown.empty() ? place.what : place.whatShown);
        Toast::Push(Toast::Level::Error, Tr("This platform cannot build here"), place.ShownLine(), 30.0f);
        m_DeployAfterBuild = false;
        return;
    }

    if (const BuildHelp length =
            CheckDevicePathLength(m_App->GetProject()->GetPath(), builder->GetName(),
                                  builder->LongestBuildPath(m_App->GetProject()->GetPath()), LongPathsOn());
        !length.Empty())
    {
        ActivityPanel::Log("Build", length.ShownLine());
        Toast::Push(Toast::Level::Warning, Tr("This build may fail on a long path"), length.ShownLine(), 20.0f);
    }

    ActivityPanel::Log("Build", "Platform: " + platform->displayName + " (" + std::to_string(platform->screenWidth) +
                                    "x" + std::to_string(platform->screenHeight) + ")");

    BuildOptions options;
    options.enableLogging = m_EnableLogging;
    options.enableInternalLogging = m_EnableInternalLogging;
    options.development = m_Development;
    options.simulate = m_Simulate && builder->SupportsSimulation();

    // Toolchain check, boot payload, package defines, build files. Shared
    // with the CLI, so a terminal build makes the same image as this button.
    // See FirmwareBuildService::PrepareBuild.
    const FirmwareOpResult prepared =
        FirmwareBuildService::PrepareBuild(m_App->GetProject()->GetPath(), *platform, *builder, m_App, options,
                                           [](const std::string& line, bool isError)
                                           {
                                               if (isError)
                                               {
                                                   ActivityPanel::LogError("Build", line);
                                               }
                                               else
                                               {
                                                   ActivityPanel::Log("Build", line);
                                               }
                                           });

    if (!prepared.success)
    {
        ActivityPanel::LogError("Build", prepared.error);
        ActivityPanel::FailProcess("Build", prepared.error);
        m_DeployAfterBuild = false;
        return;
    }

    ActivityPanel::Log("Build", "Building...");
    ActivityPanel::SetCancelCallback("Build", [builder]() { builder->Cancel(); });
    // The compiler's first error, to say when the build fails: "exit code 2"
    // tells nobody what to fix, and the error is far up the log by then.
    auto problems = std::make_shared<BuildProblemLog>();
    const std::string projectPath = m_App->GetProject()->GetPath();
    builder->Build(
        projectPath,
        [problems](const std::string& line, bool isError)
        {
            {
                std::lock_guard<std::mutex> lock(problems->mutex);
                if (IsBuildProblem(line) && problems->count++ == 0)
                {
                    problems->first = ShortBuildProblem(line);
                }
                problems->Keep(line);
            }
            if (isError)
            {
                ActivityPanel::LogError("Build", line);
            }
            else
            {
                ActivityPanel::Log("Build", line);
            }
        },
        [this, problems, projectPath](const BuildProgress& progress)
        {
            m_IsBuilding = (progress.state == BuildState::Building);
            m_BuildProgress = progress.progress;
            m_BuildStatus = progress.statusText;
            if (progress.state == BuildState::Completed)
            {
                ActivityPanel::CompleteProcess("Build");
                if (m_DeployAfterBuild)
                {
                    m_DeployAfterBuild = false;
                    m_PendingDeploy = true;
                }
            }
            else if (progress.state == BuildState::Failed)
            {
                m_DeployAfterBuild = false;
                std::string why = progress.error;
                std::string output;
                {
                    std::lock_guard<std::mutex> lock(problems->mutex);
                    if (problems->count > 0)
                    {
                        why = problems->first;
                        if (problems->count > 1)
                        {
                            why += " (and " + std::to_string(problems->count - 1) + " more in the log)";
                        }
                    }
                    output = problems->output;
                }
                ReportFailure("Build", BuildKind::Device, projectPath, output + "\n" + progress.error, why);
            }
        });
}

void BuildPanel::RefreshDeployTargets()
{
    ITargetBuilder* builder = GetActiveBuilder();
    m_DeployTargetsOwner = builder;
    m_DeployTargets = (builder != nullptr && builder->SupportsDeploy()) ? builder->EnumerateDeployTargets()
                                                                        : std::vector<DeployTarget>{};

    bool stillOffered = false;
    for (const DeployTarget& t : m_DeployTargets)
    {
        if (t.id == m_SelectedDeployTarget)
        {
            stillOffered = true;
        }
    }
    if (!stillOffered)
    {
        m_SelectedDeployTarget = m_DeployTargets.empty() ? std::string() : m_DeployTargets.front().id;
    }
}

void BuildPanel::StartDeploy()
{
    ITargetBuilder* builder = GetActiveBuilder();
    if (builder && m_App->GetProject() && builder->SupportsDeploy())
    {
        // The Activity process is named after the backend's verb: "Flash"
        // for a board, "Run" for the desktop.
        const std::string verb = builder->GetDeployLabel();
        if (!builder->IsToolchainInstalled())
        {
            ActivityPanel::LogError(verb, builder->GetToolchainStatus());
            ActivityPanel::FailProcess(verb, Tr("The tools this board needs are not installed. Install them from "
                                                "the Build panel."));
        }
        else
        {
            ActivityPanel::Log(verb, m_SelectedDeployTarget.empty() ? verb + "..."
                                                                    : verb + " -> " + m_SelectedDeployTarget + "...");
            ActivityPanel::SetCancelCallback(verb, [builder]() { builder->Cancel(); });
            auto problems = std::make_shared<BuildProblemLog>();
            const std::string projectPath = m_App->GetProject()->GetPath();
            builder->Deploy(
                projectPath, m_SelectedDeployTarget,
                [verb, problems](const std::string& line, bool isError)
                {
                    {
                        std::lock_guard<std::mutex> lock(problems->mutex);
                        problems->Keep(line);
                    }
                    if (isError)
                    {
                        ActivityPanel::LogError(verb, line);
                    }
                    else
                    {
                        ActivityPanel::Log(verb, line);
                    }
                },
                [this, verb, problems, projectPath](const BuildProgress& progress)
                {
                    m_IsUploading = (progress.state == BuildState::Deploying);
                    m_BuildProgress = progress.progress;
                    m_BuildStatus = progress.statusText;
                    if (progress.state == BuildState::Completed)
                    {
                        ActivityPanel::CompleteProcess(verb);
                    }
                    else if (progress.state == BuildState::Failed)
                    {
                        std::string output;
                        {
                            std::lock_guard<std::mutex> lock(problems->mutex);
                            output = problems->output;
                        }
                        ReportFailure(verb, BuildKind::Deploy, projectPath, output + "\n" + progress.error,
                                      progress.error);
                    }
                });
        }
    }
}

void BuildPanel::DrawPlatformSelector()
{
    auto& registry = PlatformRegistry::Instance();
    auto platforms = registry.GetPlatformDisplayList();

    std::vector<const char*> items;
    int currentIndex = -1;
    for (size_t i = 0; i < platforms.size(); i++)
    {
        items.push_back(platforms[i].second.c_str());
        if (platforms[i].first == m_SelectedPlatform)
        {
            currentIndex = static_cast<int>(i);
        }
    }

    // Select the first platform when the selected one is not in the list.
    if (currentIndex < 0 && !platforms.empty())
    {
        currentIndex = 0;
        m_SelectedPlatform = platforms[0].first;
        m_SelectedPlatformIndex = 0;
    }
    else if (currentIndex < 0)
    {
        currentIndex = 0;  // empty list
    }

    // The platform, then its add / edit / delete icons on the same row.
    BeginPropertyRow("Platform");
    const float icon = ImGui::GetFrameHeight();
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float iconsWidth = icon * 3.0f + gap * 3.0f;

    if (!items.empty())
    {
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - iconsWidth);
        if (SchematicCombo("##Platform", &currentIndex, items.data(), static_cast<int>(items.size())))
        {
            std::string chooseErr;
            if (!ChooseActivePlatform(platforms[currentIndex].first, chooseErr))
            {
                ActivityPanel::LogError("Build", chooseErr);
            }
        }
    }
    else
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(Palette::Dim, "%s", Tr("No platforms"));
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - iconsWidth));
    }

    ImGui::SameLine(0.0f, gap);
    if (RowIconButton("##addplatform", ICON_TI_PLUS, Tr("Add a platform")))
    {
        m_PlatformEditor.ShowNew();
    }

    const bool canEdit = !m_SelectedPlatform.empty() && registry.GetPlatform(m_SelectedPlatform) != nullptr;
    ImGui::SameLine(0.0f, gap);
    if (RowIconButton("##editplatform", ICON_TI_PENCIL, Tr("Edit this platform"), canEdit))
    {
        // A platform a package offers becomes the project's own first, boot
        // scene included: saving the dialog alone writes only the JSON.
        if (m_App && m_App->GetProject())
        {
            std::string adoptErr;
            if (!EnsureProjectPlatform(m_App->GetProject()->GetPath(), m_SelectedPlatform, adoptErr))
            {
                ActivityPanel::LogError("Build", adoptErr);
            }
        }
        if (const PlatformConfig* platform = registry.GetPlatform(m_SelectedPlatform))
        {
            m_PlatformEditor.ShowEdit(platform);
        }
    }

    ImGui::SameLine(0.0f, gap);
    if (RowIconButton("##deleteplatform", ICON_TI_TRASH, Tr("Delete this platform"), canEdit, /*destructive*/ true))
    {
        m_PlatformToDelete = m_SelectedPlatform;
        m_ShowDeleteConfirm = true;
    }
}

void BuildPanel::DrawPlatformOrigin()
{
    auto* project = m_App ? m_App->GetProject() : nullptr;
    if (!project || m_SelectedPlatform.empty())
    {
        return;
    }

    if (m_OriginFor != m_SelectedPlatform || m_OriginRevision != ProjectPlatformsRevision())
    {
        if (m_OriginFor != m_SelectedPlatform)
        {
            m_OriginNotice.clear();
        }
        m_Origin = GetPlatformOrigin(project->GetPath(), m_SelectedPlatform);
        m_OriginFor = m_SelectedPlatform;
        m_OriginRevision = ProjectPlatformsRevision();
    }

    if (!m_Origin.fromPackage)
    {
        return;
    }

    // Where it came from, and how it stands against that package now.
    std::string source = m_Origin.packageId;
    if (!m_Origin.adoptedVersion.empty())
    {
        source += " " + m_Origin.adoptedVersion;
    }
    BeginPropertyRow("From Package");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(source.c_str());

    if (!m_Origin.packageInstalled)
    {
        ImGui::SameLine();
        ImGui::TextColored(Palette::Dim, "%s", Tr("not installed"));
        if (ImGui::IsItemHovered())
        {
            DekiEditor::Tooltip("The platform is the project's own copy and still builds.\n"
                                "Install the package to update or restore it.");
        }
    }
    if (m_Origin.modified)
    {
        ImGui::SameLine();
        ImGui::TextColored(Palette::Dim, "%s", m_Origin.recorded ? Tr("modified") : Tr("differs from the package"));
        if (ImGui::IsItemHovered())
        {
            DekiEditor::Tooltip("Changed in this project: %s", JoinNames(m_Origin.modifiedItems).c_str());
        }
    }
    if (m_Origin.updateAvailable)
    {
        ImGui::SameLine();
        ImGui::TextColored(Palette::Amber, "%s", Tr("update available"));
        if (ImGui::IsItemHovered())
        {
            const std::string updated = JoinNames(m_Origin.updatedItems);
            if (!m_Origin.offeredVersion.empty() && m_Origin.offeredVersion != m_Origin.adoptedVersion)
            {
                DekiEditor::Tooltip("Changed in the package (%s): %s", m_Origin.offeredVersion.c_str(),
                                    updated.c_str());
            }
            else
            {
                DekiEditor::Tooltip("Changed in the package: %s", updated.c_str());
            }
        }
    }

    if (m_Origin.CanUpdate() || m_Origin.CanRestore())
    {
        BeginPropertyRow("");
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
        if (m_Origin.CanUpdate())
        {
            if (SchematicAddButton(TrLabel("Update")))
            {
                const std::string package = m_Origin.packageId;
                const PlatformSyncResult result = UpdatePlatformFromPackage(project->GetPath(), m_SelectedPlatform);
                if (!result.ok)
                {
                    ActivityPanel::LogError("Build", result.error);
                    m_OriginNotice = result.error;
                }
                else
                {
                    m_OriginNotice = Format(Tr("Updated from %s."), package);
                    if (!result.taken.empty())
                    {
                        m_OriginNotice += " " + Format(Tr("Took: %s."), JoinNames(result.taken));
                    }
                    if (!result.kept.empty())
                    {
                        m_OriginNotice +=
                            " " + Format(Tr("Kept yours, which the package also changed: %s."), JoinNames(result.kept));
                    }
                    if (const PlatformConfig* config = PlatformRegistry::Instance().GetPlatform(m_SelectedPlatform))
                    {
                        RegenerateBuildFiles(*config);
                    }
                }
            }
            if (ImGui::IsItemHovered())
            {
                DekiEditor::Tooltip("Take the package's changes and keep this project's own.");
            }
            if (m_Origin.CanRestore())
            {
                ImGui::SameLine();
            }
        }
        if (m_Origin.CanRestore())
        {
            if (SchematicAddButton(TrLabel("Restore Defaults")))
            {
                m_ShowRestoreConfirm = true;
            }
            if (ImGui::IsItemHovered())
            {
                DekiEditor::Tooltip("Replace this platform with the package's version.");
            }
        }
        ImGui::PopStyleVar();
    }

    if (!m_OriginNotice.empty())
    {
        BeginPropertyRow("");
        ImGui::TextWrapped("%s", m_OriginNotice.c_str());
    }
}

void BuildPanel::DrawToolchainStatusSummary()
{
    BeginPropertyRow("Status");
    ImGui::AlignTextToFramePadding();

    const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_SelectedPlatform);
    if (!platform)
    {
        ImGui::TextColored(Palette::Dim, "%s", Tr("Select a platform"));
        return;
    }

    ITargetBuilder* builder = BuilderRegistry::Instance().GetBuilderForPlatform(*platform);
    if (!builder)
    {
        // What builds a platform comes from a package. Say which of the two
        // usual reasons applies, and what to do about it.
        const bool failed = BuilderRegistry::Instance().PackagesFailedToBuild();
        ImGui::TextColored(Palette::Red, "%s",
                           failed ? Tr("The required package did not build")
                                  : Tr("The required package is not installed"));
        BeginPropertyRow("");
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
        if (failed)
        {
            ImGui::TextWrapped("%s", Tr("Fix the error shown in the Console, then build again."));
        }
        else
        {
            char text[320];
            snprintf(text, sizeof(text), Tr("Install the package that builds '%s' platforms in the Package Manager."),
                     platform->framework.empty() ? platform->family.c_str() : platform->framework.c_str());
            ImGui::TextWrapped("%s", text);
        }
        ImGui::PopStyleColor();
        return;
    }

    const double now = ImGui::GetTime();
    if (builder != m_ToolchainFor || ImGui::IsWindowAppearing() || now - m_ToolchainCheckedAt > 5.0)
    {
        m_ToolchainReady = builder->IsToolchainInstalled();
        m_ToolchainFor = builder;
        m_ToolchainCheckedAt = now;
    }

    if (m_ToolchainReady)
    {
        ImGui::TextColored(Palette::Green, "%s", Tr("Ready"));
        ImGui::SameLine();
        ImGui::TextColored(Palette::Dim, "%s", builder->GetName());
    }
    else
    {
        ImGui::TextColored(Palette::Red, "%s", Tr("Not installed"));
        BeginPropertyRow("");
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
        if (SchematicAddButton(TrLabel("Open Platform Manager")))
        {
            if (auto* platformMgr = m_App->GetPlatformManagerPanel())
            {
                platformMgr->SetOpen(true);
            }
        }
        ImGui::PopStyleVar();
    }
}

void BuildPanel::DrawPlatformDetails()
{
    const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_SelectedPlatform);
    if (!platform)
    {
        BeginPropertyRow("");
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(Palette::Dim, "%s", Tr("No platform selected"));
        return;
    }

    auto row = [](const char* label, const std::string& value)
    {
        BeginPropertyRow(label);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(value.c_str());
    };

    // The platform's own spelling: the editor has no list of families.
    row("Family", platform->family.empty() ? Tr("custom") : platform->family);

    // Whatever the backend thinks is worth saying about its kind of target,
    // such as chip, flash and PSRAM. The editor adds no rows of its own.
    if (ITargetBuilder* describer = BuilderRegistry::Instance().GetBuilderForPlatform(*platform))
    {
        for (const auto& [label, value] : describer->DescribePlatform(*platform))
        {
            row(label.c_str(), value);
        }
    }

    if (platform->screenWidth > 0 && platform->screenHeight > 0)
    {
        std::string display = std::to_string(platform->screenWidth) + "x" + std::to_string(platform->screenHeight);
        const float ppi =
            Deki::ScreenPixelsPerInch(platform->screenWidth, platform->screenHeight, platform->screenDiagonalInches);
        if (ppi > 0.0f)
        {
            char inches[48];
            snprintf(inches, sizeof(inches), ", %.3g\" (%.0f ppi)", platform->screenDiagonalInches, ppi);
            display += inches;
        }
        row("Display", display);
    }
}

// Stripping: what a device build leaves out (services/FeatureResolver). The
// editor's own builds never strip, since the editor must open every scene.
void BuildPanel::DrawStripping()
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }
    if (m_StripProject != project->GetPath())
    {
        m_Strip = BuildStripSettings::Load(project->GetPath());
        m_StripProject = project->GetPath();
        m_StripSummary.clear();
    }

    bool changed = false;
    InspectorUtils::SetNextRowTooltip("Leave out a feature none of whose components any scene or source names. "
                                      "Pin a feature in the Package Manager if a script creates it in a way the "
                                      "scan cannot see.");
    BeginPropertyRow("Unused Components");
    changed |= SchematicCheckbox("##stripcomponents", &m_Strip.stripUnusedComponents);
    InspectorUtils::SetNextRowTooltip("Leave out a package none of whose components any scene or source names, and "
                                      "that nothing kept requires. Packages without components (drivers, "
                                      "protocols) are never touched.");
    BeginPropertyRow("Unused Packages");
    changed |= SchematicCheckbox("##strippackages", &m_Strip.stripUnusedPackages);
    if (changed)
    {
        m_Strip.Save(project->GetPath());
        m_StripSummary.clear();
    }

    if (m_StripSummary.empty())
    {
        m_StripSummary = ComputeStripPlan(project->GetPath(), project->GetActivePlatformId()).summary;
    }
    InspectorUtils::SetNextRowTooltip("Simulator and firmware builds only.");
    BeginPropertyRow("Leaves Out");
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
    ImGui::TextWrapped("%s", m_StripSummary.c_str());
    ImGui::PopStyleColor();
    BeginPropertyRow("");
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0.5f, 0.5f));
    if (SchematicAddButton(TrLabel("Recompute")))
    {
        m_StripSummary.clear();
    }
    ImGui::PopStyleVar();
}

bool BuildPanel::ChooseActivePlatform(const std::string& platformId, std::string& error)
{
    Project* project = m_App ? m_App->GetProject() : nullptr;
    if (!project)
    {
        error = "no project open";
        return false;
    }
    const std::string projectPath = project->GetPath();
    if (!platformId.empty())
    {
        // A platform a package offers becomes the project's own copy now, so
        // it can be edited and has its boot scene.
        if (!EnsureProjectPlatform(projectPath, platformId, error))
        {
            return false;
        }
        if (!PlatformRegistry::Instance().GetPlatform(platformId))
        {
            error = "no platform '" + platformId + "' in this project, its packages or the installed board packs";
            return false;
        }
    }
    SetSelectedPlatform(platformId);
    project->SetActivePlatformId(platformId);
    if (!project->Save())
    {
        error = "could not save the project";
        return false;
    }
    m_App->ApplyEditorTarget();

    const PlatformConfig* config = PlatformRegistry::Instance().GetPlatform(platformId);
    ITargetBuilder* platformBuilder = GetActiveBuilder();
    if (config && platformBuilder)
    {
        std::vector<std::string> packageDefines;
        if (auto* pkgPanel = m_App->GetPackageManagerPanel())
        {
            pkgPanel->ScanProjectForPackageUsage();
            packageDefines = pkgPanel->GetRequiredBuildDefines();
        }
        const std::string processName = "Regenerate " + config->displayName;
        ActivityPanel::Log(processName, "Regenerating build files...");
        if (platformBuilder->GenerateBuildFiles(projectPath, *config, packageDefines))
        {
            ActivityPanel::CompleteProcess(processName);
        }
        else
        {
            ActivityPanel::FailProcess(processName, "Failed to regenerate build files");
        }
    }
    return true;
}

void BuildPanel::SetSelectedPlatform(const std::string& platformId)
{
    m_SelectedPlatform = platformId;

    auto platforms = PlatformRegistry::Instance().GetPlatformDisplayList();
    for (size_t i = 0; i < platforms.size(); i++)
    {
        if (platforms[i].first == platformId)
        {
            m_SelectedPlatformIndex = static_cast<int>(i);
            break;
        }
    }
}

ITargetBuilder* BuildPanel::GetActiveBuilder()
{
    const PlatformConfig* platform = PlatformRegistry::Instance().GetPlatform(m_SelectedPlatform);
    if (!platform)
    {
        return nullptr;
    }
    ITargetBuilder* builder = BuilderRegistry::Instance().GetBuilderForPlatform(*platform);
    // One backend serves every platform of its framework, and its answers
    // (can it deploy, to what, is its toolchain in) can depend on which.
    // Tell it which before asking, but not while an operation runs: that
    // reads the platform it started with.
    if (builder && !builder->IsBuilding())
    {
        builder->SetPlatformConfig(*platform);
    }
    return builder;
}

}  // namespace DekiEditor
