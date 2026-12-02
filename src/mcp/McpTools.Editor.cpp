// MCP tools that drive the editor shell rather than the open scene:
// project creation, the package manager, plugin rebuilds, and screenshot /
// frame-sequence capture of the editor's own window.
//
// McpTools.cpp covers scene and asset editing, McpTools.Build.cpp firmware.
// This file operates the application itself, which is what automation (docs
// screenshots, smoke runs) needs.

#include "McpTools.h"
#include "McpCompletion.h"
#include "services/EditorInput.h"
#include <deki-editor/Paths.h>
#include "McpToolRegistry.h"
#include "../EditorApp.h"
#include "../core/Project.h"
#include <deki-editor/build/PlatformConfig.h>
#include "../panels/ConsolePanel.h"
#include "../panels/PackageManagerPanel.h"
#include "../panels/SceneViewPanel.h"
#include "../panels/scene_view/SceneView3D.h"
#include <deki/Math.h>
#include "../services/ProjectTemplate.h"
#include "../services/HotReloadService.h"
#include "../services/EditorCapture.h"
#include "../panels/asset_browser/AssetFileOps.h"
#include <deki-editor/AssetPipeline.h>
#include <deki-editor/CommandHistory.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <set>
#include <memory>
#include <optional>
#include <stdexcept>

namespace fs = std::filesystem;

namespace DekiEditor
{

namespace
{

Project* RequireProject(EditorApp* editor)
{
    Project* project = editor->GetProject();
    if (!project)
    {
        throw std::runtime_error("No project open");
    }
    return project;
}

PackageManagerPanel* RequirePackagePanel(EditorApp* editor)
{
    auto* panel = editor->GetPackageManagerPanel();
    if (!panel)
    {
        throw std::runtime_error("Package manager not available");
    }
    return panel;
}

// Reads an optional pixel rect from the arguments. Missing or empty means the
// whole window, which ResolveRect treats as the framebuffer.
EditorCapture::Region ReadRegion(const nlohmann::json& args)
{
    EditorCapture::Region r;
    r.x = args.value("x", 0.0f);
    r.y = args.value("y", 0.0f);
    r.w = args.value("width", 0.0f);
    r.h = args.value("height", 0.0f);
    return r;
}

// Holds an input tool's reply (McpCompletion) until the queued input has
// played and the editor has drawn one more frame after it, so the call returns
// once what it does has happened: a clicked button has run, a popup it opens
// is up. Input plays one step per frame, before the panels are drawn, and the
// poll runs after them, so the first empty queue means the last step was drawn
// this frame and the second that a frame has followed it.
void ReplyWhenInputPlayed(nlohmann::json result)
{
    auto emptyBefore = std::make_shared<bool>(false);
    McpCompletion::Defer(
        [result, emptyBefore]() -> std::optional<nlohmann::json>
        {
            if (EditorInput::Get().HasPendingWork())
            {
                *emptyBefore = false;
                return std::nullopt;
            }
            if (!*emptyBefore)
            {
                *emptyBefore = true;
                return std::nullopt;
            }
            nlohmann::json done = result;
            done["status"] = "done";
            return done;
        });
}

}  // namespace

// An MCP call cannot answer the unsaved-changes prompt, so a call that would
// replace the open scene refuses while it has unsaved changes, unless told to
// discard them.
static void RequireSceneSavedOrDiscarded(EditorApp* editor, const nlohmann::json& args)
{
    if (!editor || !editor->GetCurrentScene() || args.value("discard_changes", false))
    {
        return;
    }
    auto& history = CommandHistory::Instance();
    const bool dirty = editor->IsStopped() ? history.IsDirty() : history.IsSavedAsideDirty();
    if (dirty)
    {
        throw std::runtime_error("The open scene has unsaved changes. Save it first (save_scene), "
                                 "or pass discard_changes: true to drop them.");
    }
}

void RegisterEditorTools(McpToolRegistry& registry, EditorApp* editor)
{
    // ── Project ──────────────────────────────────────────────────────────────

    registry.Register(
        { "create_project",
          "Create a new Deki project on disk and optionally open it. Mirrors the "
          "New Project dialog: scaffolds project/{src,assets,platforms}, a default "
          "Simulator platform, deki.json, .gitignore, and the default render pipeline.",
          { { "type", "object" },
            { "properties",
              { { "parent_path",
                  { { "type", "string" }, { "description", "Directory the project folder is created in" } } },
                { "name", { { "type", "string" }, { "description", "Project name (also the folder name)" } } },
                { "platform_id",
                  { { "type", "string" },
                    { "description", "Platform to generate build files for (see list_platforms). Omit for none." } } },
                { "open",
                  { { "type", "boolean" }, { "description", "Open the project after creating it (default true)" } } },
                { "discard_changes",
                  { { "type", "boolean" },
                    { "description", "When opening it: drop the open scene's unsaved changes instead of refusing "
                                     "(default false)" } } } } },
            { "required", nlohmann::json::array({ "parent_path", "name" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string parent = args.at("parent_path").get<std::string>();
              const std::string name = args.at("name").get<std::string>();

              const PlatformConfig* platform = nullptr;
              if (args.contains("platform_id") && args["platform_id"].is_string())
              {
                  const std::string id = args["platform_id"].get<std::string>();
                  platform = PlatformRegistry::Instance().GetPlatform(id);
                  if (!platform)
                  {
                      throw std::runtime_error("Unknown platform: " + id);
                  }
              }

              const fs::path projectPath = fs::path(parent) / name;
              if (fs::exists(projectPath))
              {
                  throw std::runtime_error("Path already exists: " + projectPath.string());
              }
              if (args.value("open", true))
              {
                  RequireSceneSavedOrDiscarded(editor, args);
              }

              if (!ProjectTemplate::CreateProject(parent, name, platform))
              {
                  throw std::runtime_error("Project creation failed (check permissions)");
              }

              const bool open = args.value("open", true);
              if (open)
              {
                  editor->OpenProjectShowingProgress(projectPath.string());
              }

              return { { "path", projectPath.string() }, { "opened", open } };
          } });

    registry.Register(
        { "open_project",
          "Open an existing Deki project (the folder containing deki.json). Restores "
          "missing packages, imports assets, and queues a plugin build. A project made with an "
          "older Deki opens only upgraded: without \"upgrade\": true it is refused, saying what the "
          "upgrade would change, and left as it is.",
          { { "type", "object" },
            { "properties",
              { { "path", { { "type", "string" }, { "description", "Project root path" } } },
                { "upgrade",
                  { { "type", "boolean" },
                    { "description",
                      "Upgrade a project made with an older Deki as it opens: rename the old names in its "
                      "files and move its packages from an older release to this one (default false)" } } },
                { "discard_changes",
                  { { "type", "boolean" },
                    { "description",
                      "Drop the open scene's unsaved changes instead of refusing (default false)" } } } } },
            { "required", nlohmann::json::array({ "path" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string path = args.at("path").get<std::string>();
              if (!fs::exists(fs::path(path) / "deki.json"))
              {
                  throw std::runtime_error("No deki.json at " + path);
              }
              RequireSceneSavedOrDiscarded(editor, args);

              if (args.value("upgrade", false))
              {
                  editor->ApproveProjectUpgrade(path);
              }
              if (!editor->OpenProjectShowingProgress(path))
              {
                  throw std::runtime_error(editor->GetOpenProjectError());
              }

              auto* project = editor->GetProject();
              return { { "path", path },
                       { "opened", project != nullptr },
                       { "name", project ? project->GetName() : "" } };
          } });

    // ── Packages ──────────────────────────────────────────────────────────────

    registry.Register(
        { "list_packages",
          "List Deki packages from the registry plus what the open project has "
          "installed. Blocks on the registry fetch the first time (cached after).",
          { { "type", "object" },
            { "properties",
              { { "refresh",
                  { { "type", "boolean" },
                    { "description", "Re-fetch the registry index before listing (default true)" } } } } } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              RequireProject(editor);
              auto* panel = RequirePackagePanel(editor);

              bool registryOk = true;
              if (args.value("refresh", true))
              {
                  registryOk = panel->RefreshPackagesBlocking(30);
              }

              nlohmann::json packages = nlohmann::json::array();
              for (const auto& pkg : panel->GetPackages())
              {
                  packages.push_back({ { "id", pkg.id },
                                       { "displayName", pkg.displayName },
                                       { "description", pkg.description },
                                       { "installed", pkg.isInstalled },
                                       { "installedVersion", pkg.installedVersion },
                                       { "latest", pkg.availableVersions.empty() ? "" : pkg.availableVersions[0] },
                                       { "requires", pkg.requiredPackages } });
              }
              return { { "registryReachable", registryOk }, { "packages", packages } };
          } });

    registry.Register(
        { "install_package",
          "Install a package by registry id (e.g. \"deki-2d\") into the open project, "
          "with its declared dependencies. Clones via git and queues a rebuild - this "
          "blocks for as long as the clone takes.",
          { { "type", "object" },
            { "properties",
              { { "id", { { "type", "string" }, { "description", "Registry package id, e.g. deki-2d" } } },
                { "version",
                  { { "type", "string" },
                    { "description", "Tag or \"branch:name\". Omit for the registry's latest." } } } } },
            { "required", nlohmann::json::array({ "id" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              RequireProject(editor);
              auto* panel = RequirePackagePanel(editor);

              const std::string id = args.at("id").get<std::string>();
              const std::string version = args.value("version", "");

              // Nothing can be installed before the registry index is known.
              panel->RefreshPackagesBlocking(30);

              std::string message;
              const bool ok = panel->InstallPackageById(id, version, message);
              if (!ok)
              {
                  throw std::runtime_error(message);
              }

              return { { "id", id }, { "message", message } };
          } });

    registry.Register({ "rebuild",
                        "Force a full rebuild of the project's package DLLs and plugin DLL, then "
                        "reload them. Returns once the build and the reload are done; a running "
                        "editor keeps drawing meanwhile. Run this after installing packages or "
                        "editing C++ sources. hasErrors says whether it failed, and errors gives "
                        "each failed step's error lines, led by the package or step.",
                        { { "type", "object" }, { "properties", nlohmann::json::object() } },
                        [editor](const nlohmann::json&) -> nlohmann::json
                        {
                            auto* project = RequireProject(editor);
                            auto* hotReload = editor->GetHotReloadService();
                            if (!hotReload)
                            {
                                throw std::runtime_error("Hot reload service not available");
                            }

                            hotReload->ForceNextBuild();
                            hotReload->RequestBuildCheck(project->GetPath());

                            // In the live editor the build runs as one after a
                            // code edit does: on its own thread, pumped and
                            // reloaded by the frame loop, so the editor keeps
                            // drawing. The reply waits for it.
                            if (McpCompletion::CanDefer())
                            {
                                McpCompletion::Defer(
                                    [hotReload]() -> std::optional<nlohmann::json>
                                    {
                                        if (hotReload->HasPendingBuild() || hotReload->IsBuilding())
                                        {
                                            return std::nullopt;
                                        }
                                        return nlohmann::json{ { "built", true },
                                                               { "hasErrors", hotReload->HasBuildErrors() },
                                                               { "errors", hotReload->GetLastBuildErrors() } };
                                    },
                                    std::chrono::seconds(840));
                                return nlohmann::json::object();
                            }

                            hotReload->RunPendingBuildNow();

                            return { { "built", true },
                                     { "hasErrors", hotReload->HasBuildErrors() },
                                     { "errors", hotReload->GetLastBuildErrors() } };
                        } });

    // ── Assets ───────────────────────────────────────────────────────────────

    registry.Register(
        { "import_asset",
          "Copy a file from anywhere on disk into the project's assets tree and "
          "import it (assigns a GUID, converts to the engine's binary format).",
          { { "type", "object" },
            { "properties",
              { { "source_path", { { "type", "string" }, { "description", "File to import" } } },
                { "dest_subdir",
                  { { "type", "string" },
                    { "description",
                      "Subdirectory under project/assets/, e.g. \"sprites\". Default: assets root." } } } } },
            { "required", nlohmann::json::array({ "source_path" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              auto* project = RequireProject(editor);
              auto* pipeline = editor->GetAssetPipeline();
              if (!pipeline)
              {
                  throw std::runtime_error("Asset pipeline not available");
              }

              const fs::path source = args.at("source_path").get<std::string>();
              if (!fs::exists(source))
              {
                  throw std::runtime_error("No such file: " + source.string());
              }

              fs::path destDir = fs::path(GetAssetsDirectory(project->GetPath()));
              if (args.contains("dest_subdir") && args["dest_subdir"].is_string())
              {
                  destDir /= args["dest_subdir"].get<std::string>();
              }

              std::error_code ec;
              fs::create_directories(destDir, ec);
              const fs::path dest = destDir / source.filename();
              fs::copy_file(source, dest, fs::copy_options::overwrite_existing, ec);
              if (ec)
              {
                  throw std::runtime_error("Copy failed: " + ec.message());
              }

              pipeline->ImportAllAssets();

              return { { "path", dest.string() } };
          } });

    registry.Register(
        { "move_asset",
          "Move or rename an asset or folder under assets/, with its .data sidecar, so its GUID and every "
          "reference to it keep working. The open scene and the project's startup scene follow it. Refuses to "
          "overwrite.",
          { { "type", "object" },
            { "properties",
              { { "from",
                  { { "type", "string" },
                    { "description", "Project-relative path, e.g. assets/scenes/level.scene" } } },
                { "to", { { "type", "string" }, { "description", "Project-relative path it moves to" } } } } },
            { "required", nlohmann::json::array({ "from", "to" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              auto* project = RequireProject(editor);
              const fs::path root(project->GetPath());
              const fs::path assets = fs::path(GetAssetsDirectory(project->GetPath())).lexically_normal();
              const fs::path from = (root / args.at("from").get<std::string>()).lexically_normal();
              const fs::path to = (root / args.at("to").get<std::string>()).lexically_normal();

              auto insideAssets = [&assets](const fs::path& p)
              {
                  const std::string rel = p.lexically_relative(assets).generic_string();
                  return !rel.empty() && rel != "." && rel.rfind("..", 0) != 0;
              };
              if (!insideAssets(from) || !insideAssets(to))
              {
                  throw std::runtime_error("from and to must both be under assets/");
              }
              if (!fs::exists(from))
              {
                  throw std::runtime_error("No such asset: " + args.at("from").get<std::string>());
              }
              if (fs::exists(to))
              {
                  throw std::runtime_error(args.at("to").get<std::string>() + " already exists");
              }

              std::error_code ec;
              fs::create_directories(to.parent_path(), ec);
              if (!AssetFileOps::MoveWithData(from.string(), to.string(), editor->GetAssetPipeline(),
                                              project->GetPath()))
              {
                  throw std::runtime_error("Could not move " + args.at("from").get<std::string>());
              }
              editor->FollowMovedAsset(from.string(), to.string());

              return { { "from", args.at("from") },
                       { "to", args.at("to") },
                       { "startupScene", project->GetStartupScene() } };
          } });

    registry.Register(
        { "set_startup_scene",
          "Set the scene the game starts in, as the Project Settings panel does. Saves deki.json.",
          { { "type", "object" },
            { "properties",
              { { "path",
                  { { "type", "string" },
                    { "description", "The scene, project-relative, e.g. assets/scenes/menu.scene" } } } } },
            { "required", nlohmann::json::array({ "path" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              auto* project = RequireProject(editor);
              const fs::path assets = fs::path(GetAssetsDirectory(project->GetPath())).lexically_normal();
              const fs::path scene =
                  (fs::path(project->GetPath()) / args.at("path").get<std::string>()).lexically_normal();
              const std::string rel = scene.lexically_relative(assets).generic_string();
              if (rel.empty() || rel.rfind("..", 0) == 0 || scene.extension() != ".scene" || !fs::exists(scene))
              {
                  throw std::runtime_error(args.at("path").get<std::string>() + " is not a scene under assets/");
              }
              project->SetStartupScene(rel);
              if (!project->Save())
              {
                  throw std::runtime_error("could not save deki.json");
              }
              return { { "startupScene", project->GetStartupScene() } };
          } });

    registry.Register(
        { "get_console",
          "Read the Console: its newest entries, oldest first, each with time, level, message, how many "
          "times it repeated, and the source file and line when it has one. A crash in play mode is an "
          "Error entry with its stack trace.",
          { { "type", "object" },
            { "properties",
              { { "limit", { { "type", "integer" }, { "description", "Most entries to return (default 50)" } } },
                { "levels",
                  { { "type", "array" },
                    { "items", { { "type", "string" }, { "enum", nlohmann::json::array({ "Error", "Warning", "Info", "Debug", "Editor" }) } } },
                    { "description", "Which levels to return (default Error, Warning and Info)" } } },
                { "contains", { { "type", "string" }, { "description", "Only entries containing this text, any case" } } } } } },
          [](const nlohmann::json& args) -> nlohmann::json
          {
              ConsolePanel* console = ConsolePanel::GetInstance();
              if (!console)
              {
                  throw std::runtime_error("The Console is not open yet");
              }
              const size_t limit = args.contains("limit") ? args["limit"].get<size_t>() : 50;
              std::set<::Deki::LogLevel> levels;
              const nlohmann::json names = args.contains("levels")
                                               ? args["levels"]
                                               : nlohmann::json::array({ "Error", "Warning", "Info" });
              for (const auto& n : names)
              {
                  const std::string name = n.get<std::string>();
                  for (::Deki::LogLevel l : { ::Deki::LogLevel::Error, ::Deki::LogLevel::Warning, ::Deki::LogLevel::Info,
                                              ::Deki::LogLevel::Debug, ::Deki::LogLevel::Editor })
                  {
                      if (name == ConsolePanel::LevelName(l))
                      {
                          levels.insert(l);
                      }
                  }
              }
              nlohmann::json entries = nlohmann::json::array();
              for (const LogEntry& e : console->RecentEntries(limit, levels, args.value("contains", std::string())))
              {
                  const auto t = std::chrono::system_clock::to_time_t(e.timestamp);
                  std::tm tm{};
#ifdef _WIN32
                  localtime_s(&tm, &t);
#else
                  localtime_r(&t, &tm);
#endif
                  char time[16];
                  std::snprintf(time, sizeof(time), "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
                  nlohmann::json row = { { "time", time },
                                         { "level", ConsolePanel::LevelName(e.level) },
                                         { "message", e.message },
                                         { "count", e.count } };
                  if (!e.sourceFile.empty())
                  {
                      row["file"] = e.sourceFile;
                      row["line"] = e.sourceLine;
                  }
                  entries.push_back(std::move(row));
              }
              return { { "entries", entries } };
          } });

    // ── Dialogs ──────────────────────────────────────────────────────────────

    registry.Register(
        { "get_dialog",
          "Report whether a modal dialog is holding the editor. MCP requests keep "
          "being serviced while a modal is up, so a caller that does not check "
          "this can issue a run of commands that all report success while the "
          "editor is still on the scene the dialog is guarding.",
          { { "type", "object" }, { "properties", nlohmann::json::object() } },
          [editor](const nlohmann::json&) -> nlohmann::json
          {
              const bool unsaved = editor->IsUnsavedChangesDialogOpen();

              // Any other modal still shows up as a live ImGui window, so report
              // those too even though they have no typed answer yet.
              nlohmann::json others = nlohmann::json::array();
              for (const auto& p : EditorCapture::ListPanels())
              {
                  if (!p.visible || p.docked)
                  {
                      continue;
                  }
                  if (p.name == "DockSpace" || p.name.rfind("Debug##", 0) == 0)
                  {
                      continue;
                  }
                  others.push_back(p.name);
              }

              const bool upgrade = editor->IsUpgradeDialogOpen();
              const bool checks = editor->IsProjectChecksDialogOpen();
              // The crash-recovery window is modal too: the game stands still
              // behind it. answer_dialog "later" puts it away.
              const bool recovery = editor->IsRecoveryDialogOpen();
              nlohmann::json result = { { "unsavedChangesDialog", unsaved },
                                        { "upgradeDialog", upgrade },
                                        { "projectChecksDialog", checks },
                                        { "recoveryDialog", recovery },
                                        { "blocking", unsaved || upgrade || checks || recovery },
                                        { "floatingWindows", others } };
              // A project from an older Deki, waiting to be upgraded before it
              // opens: what the upgrade would do, so a caller can decide.
              if (upgrade)
              {
                  const ProjectUpgrade& plan = editor->GetPendingUpgrade();
                  nlohmann::json packages = nlohmann::json::array();
                  for (const auto& p : plan.packages)
                  {
                      packages.push_back({ { "id", p.id },
                                           { "version", p.version },
                                           { "madeFor", p.minEngine },
                                           { "editable", p.editable } });
                  }
                  result["upgrade"] = { { "project", editor->GetPendingUpgradePath() },
                                        { "files", plan.files },
                                        { "packages", packages },
                                        { "description", plan.Describe() } };
              }
              return result;
          } });

    registry.Register({ "answer_dialog",
                        "Answer a dialog without clicking. The unsaved-changes dialog: \"save\", \"discard\" or "
                        "\"cancel\" (\"save\" fails if the scene has no path yet - give it one with save_scene_as "
                        "first). The crash-recovery window (Recover Scenes): \"later\", which dismisses it and "
                        "keeps every recovered file for the next open. The Upgrade Project dialog (a project "
                        "made with an older Deki, which does not open until it is upgraded): \"upgrade\", which "
                        "upgrades and opens it, or \"cancel\", which leaves it closed and unchanged. The Breaking "
                        "Changes checklist: \"close\"; anything unticked comes back at the next open. "
                        "Applied on the next frame.",
                        { { "type", "object" },
                          { "properties",
                            { { "answer",
                                { { "type", "string" },
                                  { "enum",
                                    nlohmann::json::array({ "save", "discard", "cancel", "later", "upgrade", "close" }) } } } } },
                          { "required", nlohmann::json::array({ "answer" }) } },
                        [editor](const nlohmann::json& args) -> nlohmann::json
                        {
                            const std::string answer = args.at("answer").get<std::string>();
                            // Restoring or discarding recovered scenes overwrites or
                            // deletes a person's work, so neither is offered here.
                            if (editor->IsUpgradeDialogOpen() && (answer == "upgrade" || answer == "cancel"))
                            {
                                editor->AnswerUpgradeDialog(answer == "upgrade");
                                return { { "answered", answer } };
                            }
                            if (answer == "close")
                            {
                                if (!editor->IsProjectChecksDialogOpen())
                                {
                                    throw std::runtime_error("The Breaking Changes checklist is not open");
                                }
                                editor->CloseProjectChecksDialog();
                                return { { "answered", answer } };
                            }
                            if (answer == "upgrade")
                            {
                                throw std::runtime_error("The Upgrade Project dialog is not open");
                            }
                            if (answer == "later")
                            {
                                if (!editor->IsRecoveryDialogOpen())
                                {
                                    throw std::runtime_error("The crash-recovery window is not open");
                                }
                                editor->PostponeRecoveryDialog();
                                return { { "answered", answer } };
                            }
                            if (!editor->IsUnsavedChangesDialogOpen())
                            {
                                throw std::runtime_error("No unsaved-changes dialog is open");
                            }

                            DialogAnswer value;
                            if (answer == "save")
                            {
                                value = DialogAnswer::Save;
                            }
                            else if (answer == "discard")
                            {
                                value = DialogAnswer::Discard;
                            }
                            else if (answer == "cancel")
                            {
                                value = DialogAnswer::Cancel;
                            }
                            else
                            {
                                throw std::runtime_error("answer must be save, discard, cancel or later");
                            }

                            editor->AnswerUnsavedChangesDialog(value);
                            return { { "answered", answer } };
                        } });

    // ── Breaking changes ───────────────────────────────────────────────────────

    registry.Register(
        { "run_project_checks",
          "What this project has to migrate by hand because of breaking changes in a newer Deki: the same "
          "checklist the editor shows when it opens. Scans the project and changes nothing in its scenes "
          "or code. Each check has an id, the release with the change, what to do, and its findings "
          "(\"scene: object path\" or \"file:line\"; none when no scan can see the change). Only checks "
          "still to do are listed. Tick one with set_project_check once it is migrated.",
          { { "type", "object" }, { "properties", nlohmann::json::object() } },
          [editor](const nlohmann::json&) -> nlohmann::json
          {
              Project* project = RequireProject(editor);
              nlohmann::json checks = nlohmann::json::array();
              for (const ProjectCheck& check : RunProjectChecks(project->GetPath()))
              {
                  checks.push_back({ { "id", check.id },
                                     { "version", check.version },
                                     { "title", check.title },
                                     { "todo", check.todo },
                                     { "findings", check.findings } });
              }
              return { { "checks", checks } };
          } });

    registry.Register({ "set_project_check",
                        "Tick a check from run_project_checks, or untick it with done=false. Written to deki.json; "
                        "an open checklist follows.",
                        { { "type", "object" },
                          { "properties",
                            { { "id", { { "type", "string" } } },
                              { "done", { { "type", "boolean" }, { "default", true } } } } },
                          { "required", nlohmann::json::array({ "id" }) } },
                        [editor](const nlohmann::json& args) -> nlohmann::json
                        {
                            RequireProject(editor);
                            const std::string id = args.at("id").get<std::string>();
                            const bool done = args.value("done", true);
                            std::string why;
                            if (!editor->SetProjectCheck(id, done, why))
                            {
                                throw std::runtime_error(why);
                            }
                            return { { "id", id }, { "done", done } };
                        } });

    // ── Capture ──────────────────────────────────────────────────────────────

    registry.Register({ "list_panels",
                        "List the editor's live ImGui windows with their pixel rects. Use the "
                        "names as the `panel` argument to screenshot / capture_sequence / focus_panel. "
                        "A docked panel whose tab is not selected reports visible=false.",
                        { { "type", "object" }, { "properties", nlohmann::json::object() } },
                        [](const nlohmann::json&) -> nlohmann::json
                        {
                            nlohmann::json panels = nlohmann::json::array();
                            for (const auto& p : EditorCapture::ListPanels())
                            {
                                panels.push_back({ { "name", p.name },
                                                   { "x", p.x },
                                                   { "y", p.y },
                                                   { "width", p.w },
                                                   { "height", p.h },
                                                   { "visible", p.visible },
                                                   { "docked", p.docked } });
                            }
                            return { { "panels", panels } };
                        } });

    // list_panels and focus_panel only see windows that are being drawn, and a
    // panel closed in the layout is not: this is the Window menu's checkbox.
    registry.Register(
        { "open_panel",
          "Open or close one of the editor's panels, as its Window menu entry does. "
          "Ids are the panels' own (\"Build\", \"Console\", \"Hierarchy\", ...); the "
          "error for an unknown id lists them. A panel opened this way appears in "
          "list_panels from the next frame.",
          { { "type", "object" },
            { "properties",
              { { "id", { { "type", "string" }, { "description", "Panel id" } } },
                { "open", { { "type", "boolean" }, { "description", "false to close it (default true)" } } } } },
            { "required", nlohmann::json::array({ "id" }) } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              if (!editor)
              {
                  throw std::runtime_error("open_panel needs the editor window");
              }

              const std::string id = args.at("id").get<std::string>();
              const bool open = args.value("open", true);

              std::string known;
              for (IPanel* panel : editor->GetPanels())
              {
                  if (id == panel->Id())
                  {
                      panel->SetOpen(open);
                      return { { "id", id }, { "open", open } };
                  }
                  known += (known.empty() ? "" : ", ") + std::string(panel->Id());
              }
              throw std::runtime_error("no panel '" + id + "'. Panels: " + known);
          } });

    registry.Register(
        { "focus_panel",
          "Select a docked panel's tab so it is actually drawn. Returns once the tab "
          "has been drawn, so it can be screenshot or clicked straight away.",
          { { "type", "object" },
            { "properties",
              { { "name", { { "type", "string" }, { "description", "Panel name from list_panels" } } } } },
            { "required", nlohmann::json::array({ "name" }) } },
          [](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string name = args.at("name").get<std::string>();
              EditorCapture::Get().RequestFocus(name);
              // Applied at the top of the next frame and drawn in it; the
              // second poll is after a frame has drawn the selected tab.
              auto polls = std::make_shared<int>(0);
              McpCompletion::Defer(
                  [name, polls]() -> std::optional<nlohmann::json>
                  {
                      if (++*polls < 2)
                      {
                          return std::nullopt;
                      }
                      return nlohmann::json{ { "focused", name } };
                  });
              return { { "focused", name } };
          } });

    registry.Register(
        { "scene_view_camera",
          "Read or move the Scene view's 3D camera, the editor's own (never part of the scene, so nothing is "
          "changed or saved). With no arguments, returns where it is: eye, target (the point it orbits round), "
          "yaw and pitch in degrees (yaw 0 looks down -Z, pitch positive looks up), distance, fov and fly_speed. "
          "eye with look_at puts the eye there looking at that point. look_at alone moves the point looked at, "
          "keeping the angle and distance. eye alone moves the eye, keeping the angle. yaw, pitch and distance "
          "turn the view about its eye (or with look_at, set the angle and distance round that point). "
          "view_3d switches the Scene view to its 3D view first (a project with depth). Returns once a frame "
          "has drawn the new view, so it can be screenshot straight away.",
          { { "type", "object" },
            { "properties",
              { { "eye",
                  { { "type", "array" }, { "items", { { "type", "number" } } }, { "description", "[x, y, z]" } } },
                { "look_at",
                  { { "type", "array" }, { "items", { { "type", "number" } } }, { "description", "[x, y, z]" } } },
                { "yaw", { { "type", "number" }, { "description", "Degrees about Y; 0 looks down -Z" } } },
                { "pitch", { { "type", "number" }, { "description", "Degrees; positive looks up" } } },
                { "distance", { { "type", "number" }, { "description", "Metres from the eye to the target" } } },
                { "fly_speed",
                  { { "type", "number" }, { "description", "How fast right-drag W A S D fly, metres a second" } } },
                { "view_3d", { { "type", "boolean" }, { "description", "Switch the Scene view to 3D (true) or 2D" } } } } } },
          [editor](const nlohmann::json& args) -> nlohmann::json
          {
              SceneViewPanel* panel = editor ? editor->GetSceneViewPanel() : nullptr;
              if (!panel || !panel->View3D())
              {
                  throw std::runtime_error("no Scene view");
              }
              const auto vec3 = [&args](const char* key, Deki::Vector3& out)
              {
                  if (!args.contains(key))
                  {
                      return false;
                  }
                  const nlohmann::json& v = args.at(key);
                  if (!v.is_array() || v.size() != 3)
                  {
                      throw std::runtime_error(std::string(key) + " must be [x, y, z]");
                  }
                  out = Deki::Vector3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
                  return true;
              };
              Deki::Vector3 eye, lookAt;
              const bool hasEye = vec3("eye", eye);
              const bool hasLookAt = vec3("look_at", lookAt);
              const bool hasYaw = args.contains("yaw"), hasPitch = args.contains("pitch");
              const bool hasDistance = args.contains("distance");
              const bool moves = hasEye || hasLookAt || hasYaw || hasPitch || hasDistance;
              if (args.contains("view_3d"))
              {
                  panel->SetView3D(args.at("view_3d").get<bool>());
              }
              else if (moves && !panel->Is3D())
              {
                  throw std::runtime_error("the Scene view is in 2D; pass view_3d: true to move its 3D camera");
              }
              const float yaw = hasYaw ? args.at("yaw").get<float>() : 0.0f;
              const float pitch = hasPitch ? args.at("pitch").get<float>() : 0.0f;
              const float distance = hasDistance ? args.at("distance").get<float>() : 0.0f;
              const bool hasSpeed = args.contains("fly_speed");
              const float speed = hasSpeed ? args.at("fly_speed").get<float>() : 0.0f;
              const bool want3D = args.contains("view_3d") ? args.at("view_3d").get<bool>() : panel->Is3D();

              // Applied once the panel draws the view asked for (entering 3D
              // starts the view where the 2D one looked), then a frame more
              // so the picture shows it.
              auto state = std::make_shared<int>(0);
              auto frames = std::make_shared<int>(0);
              McpCompletion::Defer(
                  [=]() -> std::optional<nlohmann::json>
                  {
                      SceneView3D* view = panel->View3D();
                      if (*state == 0)
                      {
                          if (panel->Is3D() != want3D)
                          {
                              if (++*frames > 30)
                              {
                                  throw std::runtime_error(
                                      "the Scene view did not switch: a project without depth has no 3D view");
                              }
                              return std::nullopt;
                          }
                          if (want3D && moves)
                          {
                              const SceneView3D::Camera now = view->GetCamera();
                              const auto forward = [](float yawDeg, float pitchDeg)
                              {
                                  const float y = yawDeg * Deki::Math::kDegToRad;
                                  const float p = pitchDeg * Deki::Math::kDegToRad;
                                  return Deki::Vector3(-std::cos(p) * std::sin(y), std::sin(p),
                                                       -std::cos(p) * std::cos(y));
                              };
                              const float useYaw = hasYaw ? yaw : now.yawDegrees;
                              const float usePitch = hasPitch ? pitch : now.pitchDegrees;
                              const float useDistance = hasDistance ? distance : now.distance;
                              if (hasEye && hasLookAt)
                              {
                                  view->LookFrom(eye, lookAt);
                              }
                              else if (hasLookAt)
                              {
                                  view->SetView(lookAt, useYaw, usePitch, useDistance);
                              }
                              else
                              {
                                  // The eye stays (or goes where asked); the
                                  // point looked at follows the angle.
                                  const Deki::Vector3 from = hasEye ? eye : now.eye;
                                  view->SetView(from + forward(useYaw, usePitch) * useDistance, useYaw, usePitch,
                                                useDistance);
                              }
                          }
                          if (hasSpeed)
                          {
                              view->SetFlySpeed(speed);
                          }
                          *state = 1;
                          *frames = 0;
                          return std::nullopt;
                      }
                      if (++*frames < 2)
                      {
                          return std::nullopt;
                      }
                      const SceneView3D::Camera at = view->GetCamera();
                      const auto json3 = [](const Deki::Vector3& v)
                      { return nlohmann::json::array({ v.x, v.y, v.z }); };
                      return nlohmann::json{ { "view_3d", panel->Is3D() },
                                             { "eye", json3(at.eye) },
                                             { "target", json3(at.target) },
                                             { "yaw", at.yawDegrees },
                                             { "pitch", at.pitchDegrees },
                                             { "distance", at.distance },
                                             { "fov", at.fovDegrees },
                                             { "fly_speed", at.flySpeed } };
                  });
              return { { "view_3d", panel->Is3D() } };
          } });

    registry.Register(
        { "screenshot",
          "Capture the editor window (or one panel) to a PNG. Returns once the file "
          "is written (after any queued input has played and wait_frames have "
          "passed), or with the reason it could not be, such as a panel that is "
          "not drawn. No need to wait or poll for the file afterwards.",
          { { "type", "object" },
            { "properties",
              { { "path", { { "type", "string" }, { "description", "Absolute output .png path" } } },
                { "panel",
                  { { "type", "string" }, { "description", "Panel name to crop to. Omit for the whole window." } } },
                { "x", { { "type", "number" }, { "description", "Explicit rect, used when panel is omitted" } } },
                { "y", { { "type", "number" } } },
                { "width", { { "type", "number" } } },
                { "height", { { "type", "number" } } },
                { "padding",
                  { { "type", "number" },
                    { "description", "Grow the rect by this many pixels on each side (default 0)" } } },
                { "wait_frames",
                  { { "type", "integer" }, { "description", "Frames to let pass before capturing (default 2)" } } } } },
            { "required", nlohmann::json::array({ "path" }) } },
          [](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string path = args.at("path").get<std::string>();
              const uint64_t ticket =
                  EditorCapture::Get().RequestScreenshot(path, args.value("panel", ""), ReadRegion(args),
                                                         args.value("padding", 0.0f), args.value("wait_frames", 2));
              McpCompletion::Defer(
                  [path, ticket]() -> std::optional<nlohmann::json>
                  {
                      std::string error;
                      if (!EditorCapture::Get().TakeOutcome(ticket, error))
                      {
                          return std::nullopt;
                      }
                      if (!error.empty())
                      {
                          throw std::runtime_error(error);
                      }
                      return nlohmann::json{ { "path", path }, { "status", "written" } };
                  });
              return { { "path", path }, { "status", "queued" } };
          } });

    // Input. Positions are in the same pixels as a screenshot of the panel
    // (or of the window when no panel is named), so a point read off a
    // screenshot can be clicked as is. Queued and played one step per frame; each
    // call returns once its input has played (ReplyWhenInputPlayed), and a
    // screenshot asked for afterwards waits for it too.
    auto pointSchema = [](const char* extraName, nlohmann::json extra)
    {
        nlohmann::json props = { { "panel",
                                   { { "type", "string" },
                                     { "description", "Panel name from list_panels; x and y are then relative to its "
                                                      "top-left corner. Omit for the whole window." } } },
                                 { "x",
                                   { { "type", "number" },
                                     { "description", "Pixels from the left, as in a screenshot of the panel" } } },
                                 { "y", { { "type", "number" }, { "description", "Pixels from the top" } } } };
        if (extraName)
        {
            for (auto it = extra.begin(); it != extra.end(); ++it)
            {
                props[it.key()] = it.value();
            }
        }
        return nlohmann::json{ { "type", "object" },
                               { "properties", props },
                               { "required", nlohmann::json::array({ "x", "y" }) } };
    };
    auto checkPanel = [](const nlohmann::json& args)
    {
        const std::string panel = args.value("panel", "");
        if (!EditorInput::PanelExists(panel))
        {
            throw std::runtime_error("panel '" + panel +
                                     "' is not drawn; see list_panels, and focus_panel a docked tab first");
        }
        return panel;
    };

    registry.Register(
        { "click",
          "Click in the editor at a point: moves the mouse there, then presses and "
          "releases. Returns once the click has played and the editor has drawn a "
          "frame after it, so its result can be screenshot or read straight away.",
          pointSchema(
              "button",
              { { "button",
                  { { "type", "string" },
                    { "enum", nlohmann::json::array({ "left", "right", "middle" }) },
                    { "description", "Default left" } } },
                { "double", { { "type", "boolean" }, { "description", "Double click (default false)" } } },
                { "hold_seconds",
                  { { "type", "number" },
                    { "description", "Keep the button down this long before releasing (default 0), for press states "
                                     "and long presses" } } },
                { "ctrl", { { "type", "boolean" }, { "description", "Hold Ctrl during the click (multi-select)" } } },
                { "shift", { { "type", "boolean" }, { "description", "Hold Shift during the click (range select)" } } },
                { "alt", { { "type", "boolean" }, { "description", "Hold Alt during the click" } } } }),
          [checkPanel](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string panel = checkPanel(args);
              const std::string b = args.value("button", "left");
              EditorInput::Button button = EditorInput::Button::Left;
              if (b == "right")
              {
                  button = EditorInput::Button::Right;
              }
              else if (b == "middle")
              {
                  button = EditorInput::Button::Middle;
              }
              else if (b != "left")
              {
                  throw std::runtime_error("button is left, right or middle");
              }
              const float x = args.at("x").get<float>(), y = args.at("y").get<float>();
              EditorInput::Modifiers mods;
              mods.ctrl = args.value("ctrl", false);
              mods.shift = args.value("shift", false);
              mods.alt = args.value("alt", false);
              EditorInput::Get().RequestClick(panel, x, y, button, args.value("double", false) ? 2 : 1,
                                              args.value("hold_seconds", 0.0f), mods);
              const nlohmann::json result = { { "status", "queued" }, { "x", x }, { "y", y } };
              ReplyWhenInputPlayed(result);
              return result;
          } });

    registry.Register(
        { "drag",
          "Drag with a mouse button held: press at (x, y), move to (to_x, to_y) over a "
          "number of frames, rest there, release. For moving gizmos, reparenting, "
          "dragging assets between panels and docking tabs. Each end may be relative "
          "to its own panel (panel / to_panel); both are fixed when the drag starts.",
          pointSchema(
              "to_x",
              { { "to_panel",
                  { { "type", "string" },
                    { "description",
                      "Panel the end point is relative to (default: the start's panel; \"\" for the window)" } } },
                { "to_x", { { "type", "number" }, { "description", "End point, pixels from the left" } } },
                { "to_y", { { "type", "number" }, { "description", "End point, pixels from the top" } } },
                { "frames", { { "type", "integer" }, { "description", "Frames to move over (default 12)" } } },
                { "hold_seconds",
                  { { "type", "number" },
                    { "description", "Rest at the end point before releasing (default 0.2): drop targets and dock "
                                     "overlays need the pointer to settle" } } },
                { "button",
                  { { "type", "string" },
                    { "enum", nlohmann::json::array({ "left", "right", "middle" }) },
                    { "description", "Default left" } } },
                { "ctrl", { { "type", "boolean" }, { "description", "Hold Ctrl for the whole drag" } } },
                { "shift", { { "type", "boolean" }, { "description", "Hold Shift for the whole drag" } } },
                { "alt", { { "type", "boolean" }, { "description", "Hold Alt for the whole drag" } } } }),
          [checkPanel](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string panel = checkPanel(args);
              // The end is in the start's panel unless told otherwise: a drag
              // within one panel is the common case.
              const nlohmann::json toArgs = { { "panel", args.contains("to_panel") ? args["to_panel"].get<std::string>()
                                                                                   : panel } };
              const std::string toPanel = checkPanel(toArgs);
              const std::string b = args.value("button", "left");
              EditorInput::Button button = EditorInput::Button::Left;
              if (b == "right")
              {
                  button = EditorInput::Button::Right;
              }
              else if (b == "middle")
              {
                  button = EditorInput::Button::Middle;
              }
              else if (b != "left")
              {
                  throw std::runtime_error("button is left, right or middle");
              }
              EditorInput::Modifiers mods;
              mods.ctrl = args.value("ctrl", false);
              mods.shift = args.value("shift", false);
              mods.alt = args.value("alt", false);
              EditorInput::Get().RequestDrag(panel, args.at("x").get<float>(), args.at("y").get<float>(), toPanel,
                                             args.at("to_x").get<float>(), args.at("to_y").get<float>(), button,
                                             args.value("frames", 12), args.value("hold_seconds", 0.2f), mods);
              ReplyWhenInputPlayed({ { "status", "queued" } });
              return { { "status", "queued" } };
          } });

    registry.Register(
        { "hover",
          "Move the mouse to a point and hold it there, for tooltips and hover "
          "states. A tooltip appears after about half a second, so wait that long "
          "before taking the screenshot, within the hold. The editor's frame rate "
          "varies (often well over 60), so wait_frames alone is not a time.",
          pointSchema("hold_seconds", { { "hold_seconds",
                                          { { "type", "number" },
                                            { "description", "How long to keep the mouse there (default 3)" } } } }),
          [checkPanel](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string panel = checkPanel(args);
              EditorInput::Get().RequestHover(panel, args.at("x").get<float>(), args.at("y").get<float>(),
                                              args.value("hold_seconds", 3.0f));
              ReplyWhenInputPlayed({ { "status", "queued" } });
              return { { "status", "queued" } };
          } });

    registry.Register(
        { "scroll", "Turn the mouse wheel over a point. Positive dy scrolls up (towards the top).",
          pointSchema("dy",
                      { { "dy", { { "type", "number" }, { "description", "Wheel steps, positive up" } } },
                        { "dx", { { "type", "number" }, { "description", "Horizontal wheel steps (default 0)" } } } }),
          [checkPanel](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string panel = checkPanel(args);
              EditorInput::Get().RequestScroll(panel, args.at("x").get<float>(), args.at("y").get<float>(),
                                               args.value("dx", 0.0f), args.value("dy", 0.0f));
              ReplyWhenInputPlayed({ { "status", "queued" } });
              return { { "status", "queued" } };
          } });

    registry.Register({ "key",
                        "Press and release a key in the editor, with Ctrl, Shift or Alt held. Keys use "
                        "Dear ImGui's names: Enter, Escape, Tab, Space, Backspace, Delete, LeftArrow, "
                        "UpArrow, A..Z, 0..9, F1..F12.",
                        { { "type", "object" },
                          { "properties",
                            { { "key", { { "type", "string" } } },
                              { "ctrl", { { "type", "boolean" } } },
                              { "shift", { { "type", "boolean" } } },
                              { "alt", { { "type", "boolean" } } } } },
                          { "required", nlohmann::json::array({ "key" }) } },
                        [](const nlohmann::json& args) -> nlohmann::json
                        {
                            std::string error;
                            if (!EditorInput::Get().RequestKey(args.at("key").get<std::string>(),
                                                               args.value("ctrl", false), args.value("shift", false),
                                                               args.value("alt", false), error))
                            {
                                throw std::runtime_error(error);
                            }
                            ReplyWhenInputPlayed({ { "status", "queued" } });
                            return { { "status", "queued" } };
                        } });

    registry.Register({ "type_text",
                        "Type text into whatever has keyboard focus, e.g. a field opened with click.",
                        { { "type", "object" },
                          { "properties", { { "text", { { "type", "string" } } } } },
                          { "required", nlohmann::json::array({ "text" }) } },
                        [](const nlohmann::json& args) -> nlohmann::json
                        {
                            EditorInput::Get().RequestText(args.at("text").get<std::string>());
                            ReplyWhenInputPlayed({ { "status", "queued" } });
                            return { { "status", "queued" } };
                        } });

    registry.Register(
        { "capture_sequence",
          "Capture a PNG sequence (frame_0000.png …) into a directory, for assembling "
          "into a GIF or video outside the editor. Writes done.txt with the frame "
          "count when finished; poll for that file. Unlike screenshot it does not "
          "wait for queued input: start it, then click (hold_seconds for a press), "
          "and the recording shows the input as it plays out.",
          { { "type", "object" },
            { "properties",
              { { "dir", { { "type", "string" }, { "description", "Absolute output directory" } } },
                { "frames", { { "type", "integer" }, { "description", "Number of PNGs to write" } } },
                { "stride", { { "type", "integer" }, { "description", "Capture every Nth frame (default 1)" } } },
                { "panel",
                  { { "type", "string" }, { "description", "Panel name to crop to. Omit for the whole window." } } },
                { "x", { { "type", "number" } } },
                { "y", { { "type", "number" } } },
                { "width", { { "type", "number" } } },
                { "height", { { "type", "number" } } },
                { "padding", { { "type", "number" } } },
                { "wait_frames",
                  { { "type", "integer" }, { "description", "Frames to let pass before starting (default 2)" } } },
                { "pointer",
                  { { "type", "boolean" },
                    { "description",
                      "Show the agent pointer in the frames (default false), to record an agent at work" } } } } },
            { "required", nlohmann::json::array({ "dir", "frames" }) } },
          [](const nlohmann::json& args) -> nlohmann::json
          {
              const std::string dir = args.at("dir").get<std::string>();
              const int frames = args.at("frames").get<int>();
              if (frames <= 0)
              {
                  throw std::runtime_error("frames must be > 0");
              }

              EditorCapture::Get().RequestSequence(dir, args.value("panel", ""), ReadRegion(args),
                                                   args.value("padding", 0.0f), frames, args.value("stride", 1),
                                                   args.value("wait_frames", 2), args.value("pointer", false));

              return { { "dir", dir }, { "frames", frames }, { "status", "queued" } };
          } });
}

}  // namespace DekiEditor
