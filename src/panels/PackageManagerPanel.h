#pragma once

#include "IPanel.h"

#include "../services/PackageManager.h"
#include <deki-editor/EditorSettings.h>
#include "../services/sources/DekiRegistrySource.h"
#include <deki-editor/FeatureResolver.h>
#include <memory>
#include <vector>
#include <string>
#include <map>
#include <set>

class PackageManager;
struct ImVec4;

namespace DekiEditor
{

class EditorApp;

// Cached details parsed from package.cmake and .deki-package.json
struct PackageDetails
{
    bool loaded = false;
    int sourceCount = 0;
    std::vector<std::string> linkDeps;
    std::map<std::string, std::vector<DependencyInfo>> dependencies;
};

// A registry the user added in the panel.
struct CustomRegistryInfo
{
    std::string name;  // display name, taken from the URL
    std::string url;   // base URL; serves index.json
};

class PackageManagerPanel : public IPanel
{
public:
    const char* Id() const override { return "PackageManager"; }

    /// Puts a newly editable package on a branch. Installs check out the
    /// pinned tag, and commits made on a detached HEAD get lost.
    void OnMarkedEditable(const PackageEntry& pkg);
    PackageManagerPanel(EditorApp* app);
    ~PackageManagerPanel();

    void Draw();

    /// Scans all scenes to find which packages and features the project uses.
    void ScanProjectForPackageUsage();

    /// The build defines the project needs for a target, such as
    /// DEKI_PACKAGE_2D or DEKI_FEATURE_SPRITES.
    std::vector<std::string> GetRequiredBuildDefines(const std::string& targetPlatformId = "") const;

    // ── Headless entry points (MCP automation) ───────────────────────────────
    // These drive the same PackageManager the UI does, so an automated install
    // behaves exactly like clicking Install in the panel.

    /// Fetches the registry index and merges it into the package list, waiting
    /// up to `timeoutSeconds`. Returns false on timeout or when the registry
    /// cannot be reached; the list then keeps what was already known.
    bool RefreshPackagesBlocking(int timeoutSeconds = 30);

    /// The package list, with installed status checked against the project.
    const std::vector<PackageEntry>& GetPackages();

    /// Installs one package by registry id (e.g. "deki-2d") and its
    /// dependencies. An empty `version` means the registry's latest.
    /// Regenerates CMakeLists.txt and queues a rebuild, as OnInstallClicked
    /// does. Blocks while the installer's git clone runs.
    bool InstallPackageById(const std::string& id, const std::string& version, std::string& outMessage);

    /// Moves an installed package to the registry's release for this editor:
    /// its latest, when that one fits this editor
    /// (DekiPackageInstaller::ReleaseFitsThisEditor). Saves, regenerates and
    /// rebuilds as an install does. False, with why, when the registry cannot
    /// be reached, has no release for this editor, or the install fails.
    /// Blocks while the installer's git checkout runs.
    bool UpdateToThisEditorsRelease(const std::string& id, std::string& outMessage);

private:
    /// After packages were installed: save, reload platforms, and for a Deki
    /// package regenerate and rebuild.
    void AfterInstall(const std::string& projectPath, bool dekiPackage);

public:
private:
    void DrawToolbar();
    /// All, Installed, Updates and Available as tabs under the toolbar.
    void DrawFilterTabs();
    /// The ids of the installed packages this editor can update, core
    /// dependencies left out.
    std::vector<std::string> PackagesToUpdate() const;
    /// Updates each of PackagesToUpdate() to the registry's latest, then
    /// saves and rebuilds once. Blocks while the installer's git runs.
    void UpdateAllPackages();
    void DrawPackageList();
    void DrawPackageDetails();
    /// Empty vertical space of `cssPx` pixels at 100% scale: the panel's one
    /// way to keep text clear of the buttons and fields around it.
    void Gap(float cssPx) const;
    /// A rounded, tinted chip with the package's state in it.
    void StateChip(const std::string& text, const ImVec4& colour) const;
    /// The state line and the Install, Update and Uninstall buttons, at the
    /// top of the details pane.
    void DrawPackageActions(PackageEntry& pkg, bool isCoreDep);
    /// The newest version the registry names for the package, or "" when it
    /// names none (a package added by URL).
    std::string LatestVersionOf(const PackageEntry& pkg) const;
    /// Installs that version of the selected package, as the buttons do.
    void InstallVersion(const std::string& version);
    void DrawAddPackagePopup();
    void RefreshPackages();

    void OnPackageSelected(PackageEntry* pkg);
    void OnInstallClicked();
    void OnRemoveClicked();
    void OnAddPackageConfirmed();

    void LoadPackageDetails(const PackageEntry& pkg);

    EditorApp* m_App;
    std::unique_ptr<PackageManager> m_PackageManager;

    PackageEntry* m_SelectedPackage = nullptr;
    // The id to select again once a refresh has rebuilt the list; "" for none.
    std::string m_ReselectId;

    // The stripper's last plan (services/FeatureResolver), recomputed when the
    // build asks for defines or the details view finds it stale. Mutable
    // because GetRequiredBuildDefines() is const.
    mutable StripPlan m_StripPlan;
    mutable bool m_StripPlanValid = false;
    // The target the cached plan was made for. A plan holds only for that
    // target, so switching targets recomputes it.
    mutable std::string m_StripPlanPlatform;
    BuildStripSettings m_StripSettings;
    std::string m_StripSettingsProject;
    void DrawFeatures(const PackageEntry& pkg);
    char m_SearchFilter[256] = "";
    char m_AddPackageUrl[512] = "";
    char m_VersionInput[128] = "";    // version or branch typed by hand
    // 0 = All, 1 = Installed, 2 = Available, 3 = Updates
    int m_FilterMode = 0;
    int m_VersionMode = 0;            // 0 = version, 1 = branch
    float m_LeftPanelWidth = 280.0f;  // splitter width of the list pane
    bool m_NeedsRefresh = true;
    bool m_ShowAddPopup = false;
    std::string m_StatusMessage;

    // Details of the selected package.
    PackageDetails m_PackageDetails;

    bool m_UsageScanned = false;  // set by ScanProjectForPackageUsage()

    // Registry update checking
    std::map<std::string, std::string> m_LatestVersions;  // package id -> registry's latest version
    // package id -> the engine the registry's latest version needs. Not the
    // PackageEntry's minEngine: an installed package's entry keeps its own.
    std::map<std::string, std::string> m_LatestMinEngines;
    // Deprecated packages, from the registry, and what replaces each ("" for
    // nothing named). Not offered; a project that has one is told.
    std::map<std::string, std::string> m_ReplacedBy;
    bool m_RegistryFetching = false;

    void FetchRegistryIndex(bool forceRefresh = false);
    void FetchCustomRegistry(const CustomRegistryInfo& registry, bool forceRefresh = false);
    bool HasUpdateAvailable(const PackageEntry& pkg) const;
    bool m_RegistryFetchedOnce = false;

    // Custom registries
    std::vector<CustomRegistryInfo> m_CustomRegistries;
    bool m_ShowAddRegistryPopup = false;
    char m_AddRegistryUrl[512] = "";

    void LoadCustomRegistries(const std::string& projectPath);
    void SaveCustomRegistries(const std::string& projectPath);
    void DrawAddRegistryPopup();
};

}  // namespace DekiEditor
