#include "PackageManagerPanel.h"
#include <deki/LogSystem.h>
#include <deki/EngineVersion.h>
#include <deki-editor/Paths.h>
#include <deki-editor/IconsTabler.h>
#include <deki-editor/EditorTheme.h>
#include "../services/PackageManager.h"
#include "imgui.h"
#include "../services/GitProcess.h"
#include "../services/installers/DekiPackageInstaller.h"
#include "../widgets/Toast.h"
#include "../services/HotReloadService.h"
#include <deki-editor/EditorHttpUtils.h>
#include <deki-editor/build/BuilderRegistry.h>
#include <deki-editor/build/PlatformConfig.h>
#include <deki-editor/build/PlatformTemplates.h>
#include "../EditorApp.h"
#include "../core/Project.h"
#include <deki-editor/EditorUI.h>
#include <deki-editor/Localization.h>
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <future>
#include <chrono>
#include <nlohmann/json.hpp>

namespace DekiEditor
{

namespace
{
// Coloured text through EditorUI's float overload, as in the Platform Manager.
inline void TextCol(EditorUI& ui, const ImVec4& c, const char* s)
{
    ui.TextColored(c.x, c.y, c.z, c.w, s);
}
// `format`, already translated, with one string filled in.
std::string Format(const char* format, const std::string& value)
{
    char buf[512];
    snprintf(buf, sizeof(buf), format, value.c_str());
    return buf;
}

// What a feature's state means for a device build, in plain words: whether
// it goes in, and why. FeatureStateName() gives the short names the command
// line prints; the details view shows these.
const char* FeatureStateWords(FeatureState state)
{
    switch (state)
    {
        case FeatureState::Required: return TrMark("Always included");
        case FeatureState::Pinned: return TrMark("Included: your choice");
        case FeatureState::Used: return TrMark("Used by your project");
        case FeatureState::Kept: return TrMark("Needed by another feature");
        case FeatureState::DefaultOn: return TrMark("Included");
        case FeatureState::ForcedOff: return TrMark("Left out: your choice");
        case FeatureState::Stripped: return TrMark("Not used, so left out");
        case FeatureState::DefaultOff: return TrMark("Left out until you include it");
    }
    return "";
}

// Packs a theme colour into EditorUI's RGBA word for PushStyleColor.
inline uint32_t Pack(const ImVec4& c)
{
    return EditorUI::Rgba(static_cast<uint8_t>(c.x * 255.0f), static_cast<uint8_t>(c.y * 255.0f),
                          static_cast<uint8_t>(c.z * 255.0f), static_cast<uint8_t>(c.w * 255.0f));
}
}  // namespace

PackageManagerPanel::PackageManagerPanel(EditorApp* app)
    : m_App(app)
{
    m_PackageManager = std::make_unique<PackageManager>(app);
}

PackageManagerPanel::~PackageManagerPanel() = default;

void PackageManagerPanel::Draw()
{
    // Results of background fetches are applied here, on the main thread,
    // before anything below walks the package list. Drained even while closed,
    // so a fetch started from an open panel still completes.
    m_PackageManager->DrainMainThread();

    if (!isOpen)
    {
        return;
    }

    auto& ui = EditorUI::Get();
    ui.SetNextWindowSize(m_App->Dpi(820.0f), m_App->Dpi(520.0f), /*firstUseEver*/ true);

    // No main-window scrollbar: the split's child panes fill the window, and
    // a main scrollbar would push the right pane's own scrollbar in from the
    // window edge.
    if (ui.Begin(TrLabel("PACKAGE MANAGER###Package Manager"), &isOpen, EditorUI::WinNoScrollbar))
    {
        if (m_NeedsRefresh)
        {
            // A refresh reloads the list from the project, which drops the
            // registry's packages and the selection. Ask for the registry
            // again (its cache answers) and remember what was selected, so
            // the list stays whole and the package just installed or updated
            // stays on screen with its new state.
            if (m_SelectedPackage && m_ReselectId.empty())
            {
                m_ReselectId = m_SelectedPackage->id;
            }
            RefreshPackages();
            m_NeedsRefresh = false;
            if (!m_RegistryFetching)
            {
                m_RegistryFetchedOnce = false;
            }
        }

        // Fetch the registry index on first open (from the cache when it can).
        if (!m_RegistryFetchedOnce && !m_RegistryFetching)
        {
            m_RegistryFetchedOnce = true;
            FetchRegistryIndex(false);
            for (const auto& reg : m_CustomRegistries)
            {
                FetchCustomRegistry(reg, false);
            }
        }

        // Once the list is whole again; a fetch still running may yet grow
        // it, and that would move the entries.
        if (!m_ReselectId.empty() && m_RegistryFetchedOnce && !m_RegistryFetching)
        {
            if (!m_SelectedPackage)
            {
                for (auto& pkg : m_PackageManager->GetPackages())
                {
                    if (pkg.id == m_ReselectId)
                    {
                        OnPackageSelected(&pkg);
                        break;
                    }
                }
            }
            m_ReselectId.clear();
        }

        const float pad = m_App->Dpi(12.0f);

        if (!m_App->GetProject())
        {
            ui.Spacing();
            ui.Indent(pad);
            TextCol(ui, Palette::Dim, Tr("Open a project to manage packages."));
            ui.Unindent(pad);
        }
        else
        {
            DrawToolbar();
            DrawFilterTabs();
            DekiEditor::SearchField("##search", m_SearchFilter, sizeof(m_SearchFilter), 0.0f, /*bottomBorder*/ true);

            ui.Spacing();
            ui.Indent(pad);

            // The result of the last install or remove.
            if (!m_StatusMessage.empty())
            {
                TextCol(ui, Palette::Dim, m_StatusMessage.c_str());
                ui.Spacing();
            }

            // Resizable split: package list, thin splitter, details. No gaps
            // around the splitter, so each pane and its scrollbar sit flush
            // against it.
            float availW = 0.0f;
            ui.GetContentRegionAvail(&availW, nullptr);
            const float splitterWidth = m_App->Dpi(7.0f);  // invisible drag hit area
            const float minPanelWidth = m_App->Dpi(180.0f);
            const float maxPanelWidth = availW - minPanelWidth - splitterWidth;
            m_LeftPanelWidth = (std::max)(minPanelWidth, (std::min)(m_LeftPanelWidth, maxPanelWidth));

            // Transparent scrollbar track for both panes below; a dark track
            // looks like wasted space. The width comes from the theme, as in
            // every other panel.
            ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));

            // Left: a borderless scroll region of package cards. No horizontal
            // padding, so the cards reach the pane edges and the scrollbar sits
            // flush.
            ui.PushStyleVar(EditorUI::StyleVar::WindowPadding, 0.0f, m_App->Dpi(2.0f));
            ui.BeginChild("PackageList", m_LeftPanelWidth, 0.0f, false);
            DrawPackageList();
            ui.EndChild();
            ui.PopStyleVar();

            ui.SameLine(0.0f, 0.0f);

            // Splitter: an invisible drag area with a full-height line (faint,
            // brighter on hover, accent while dragging).
            float splitterHeight = 0.0f;
            ui.GetContentRegionAvail(nullptr, &splitterHeight);
            float spX = 0.0f, spY = 0.0f;
            ui.GetCursorScreenPos(&spX, &spY);
            ui.InvisibleButton("##PackageSplitter", splitterWidth, splitterHeight);
            const bool spHovered = ui.IsItemHovered();
            const bool spActive = ui.IsItemActive();
            if (spHovered || spActive)
            {
                ui.SetMouseCursor(EditorUI::MouseCursor::ResizeEW);
            }
            if (spActive)
            {
                float dx = 0.0f;
                ui.GetMouseDelta(&dx, nullptr);
                if (dx != 0.0f)
                {
                    m_LeftPanelWidth += dx;
                    m_LeftPanelWidth = (std::max)(minPanelWidth, (std::min)(m_LeftPanelWidth, maxPanelWidth));
                }
            }
            // The line sits on the list pane's right edge, so the list scrollbar
            // touches it; the rest of the drag area reaches into the details
            // pane's left margin, which makes it easy to grab.
            const float spLineX = static_cast<float>(static_cast<int>(spX));
            const uint32_t spCol = spActive    ? Pack(Palette::Accent)
                                   : spHovered ? Pack(Palette::Line3)
                                               : Pack(Palette::Line2);
            ui.DrawRectFilled(spLineX, spY, spLineX + m_App->Dpi(1.0f), spY + splitterHeight, spCol);

            ui.SameLine(0.0f, 0.0f);

            // Right: a borderless details pane that fills to the window's right
            // edge, so its scrollbar sits against it; the content inside keeps
            // its own left indent.
            ui.BeginChild("PackageDetails", 0.0f, 0.0f, false);
            DrawPackageDetails();
            ui.EndChild();

            ImGui::PopStyleColor();  // ScrollbarBg

            ui.Unindent(pad);

            DrawAddPackagePopup();
            DrawAddRegistryPopup();
        }
    }
    ui.End();
}

void PackageManagerPanel::DrawToolbar()
{
    auto& ui = EditorUI::Get();

    // Full-width toolbar in the Console's style, each cell an icon and what
    // it does in words. Checking for updates fetches the registry index and
    // is disabled while a fetch runs.
    //
    // A panel too narrow for the words shows the icons alone, with the words
    // as tooltips, so no cell is ever cut off or pushed out of sight.
    const int updates = static_cast<int>(PackagesToUpdate().size());
    const std::string addPackage = Tr("Add Package");
    const std::string addRegistry = Tr("Add Registry");
    const std::string check = m_RegistryFetching ? Tr("Checking for updates...") : Tr("Check for updates");
    const std::string updateAll = std::string(Tr("Update all")) + " (" + std::to_string(updates) + ")";

    float toolbarRoom = 0.0f;
    ui.GetContentRegionAvail(&toolbarRoom, nullptr);
    const float cellChrome = m_App->Dpi(22.0f);
    float wordsWidth = 0.0f;
    auto wordsCell = [](const char* icon, const std::string& text) { return std::string(icon) + "  " + text; };
    wordsWidth += ImGui::CalcTextSize(wordsCell(ICON_TI_PLUS, addPackage).c_str()).x + cellChrome;
    wordsWidth += ImGui::CalcTextSize(wordsCell(ICON_TI_DATABASE_PLUS, addRegistry).c_str()).x + cellChrome;
    wordsWidth += ImGui::CalcTextSize(wordsCell(ICON_TI_REFRESH, check).c_str()).x + cellChrome;
    if (updates > 0)
    {
        wordsWidth += ImGui::CalcTextSize(wordsCell(ICON_TI_CIRCLE_ARROW_UP, updateAll).c_str()).x + cellChrome;
    }
    const bool words = wordsWidth <= toolbarRoom;

    auto cell = [&](const char* id, const char* icon, const std::string& text, bool enabled) -> bool
    {
        if (words)
        {
            return ui.ToolbarButton(wordsCell(icon, text).c_str(), enabled);
        }
        return ui.ToolbarIconButton((std::string("##") + id).c_str(), icon, text.c_str(), enabled);
    };

    ui.BeginToolbar();
    if (cell("addPackage", ICON_TI_PLUS, addPackage, true))
    {
        m_ShowAddPopup = true;
        m_AddPackageUrl[0] = '\0';
    }
    if (cell("addRegistry", ICON_TI_DATABASE_PLUS, addRegistry, true))
    {
        m_ShowAddRegistryPopup = true;
        m_AddRegistryUrl[0] = '\0';
    }
    if (cell("refreshPackages", ICON_TI_REFRESH, check, !m_RegistryFetching))
    {
        m_NeedsRefresh = true;
        FetchRegistryIndex(true);
    }
    if (updates > 0 && cell("updateAll", ICON_TI_CIRCLE_ARROW_UP, updateAll, true))
    {
        UpdateAllPackages();
    }
    ui.EndToolbar();
}

void PackageManagerPanel::DrawFilterTabs()
{
    auto& ui = EditorUI::Get();

    int installed = 0;
    int updates = 0;
    for (const auto& pkg : m_PackageManager->GetPackages())
    {
        if (pkg.isInstalled)
        {
            ++installed;
        }
        if (HasUpdateAvailable(pkg))
        {
            ++updates;
        }
    }

    // One tab per filter, with how many packages it holds where that helps:
    // the number on Updates is what tells the user there is something to do.
    auto tab = [&](const char* text, int count, int mode)
    {
        std::string label = Tr(text);
        if (count > 0)
        {
            label += " (" + std::to_string(count) + ")";
        }
        if (ui.TabLink(label.c_str(), m_FilterMode == mode))
        {
            m_FilterMode = mode;
        }
    };

    ui.BeginTabLinks();
    tab(TrMark("All"), 0, 0);
    tab(TrMark("Installed"), installed, 1);
    tab(TrMark("Updates"), updates, 3);
    tab(TrMark("Available"), 0, 2);
    ui.EndTabLinks();
}

std::vector<std::string> PackageManagerPanel::PackagesToUpdate() const
{
    std::vector<std::string> ids;

    IPackageInstaller* installer = nullptr;
    if (auto* project = m_App->GetProject())
    {
        installer = m_PackageManager->GetInstallerForProject(project->GetPath());
    }

    for (const auto& pkg : m_PackageManager->GetPackages())
    {
        if (!HasUpdateAvailable(pkg) || pkg.id.empty())
        {
            continue;
        }
        if (installer && installer->IsCoreDependency(pkg.name))
        {
            continue;
        }
        // A latest release made for a newer editor is not an update this
        // editor can take.
        if (const auto minEngine = m_LatestMinEngines.find(pkg.id);
            minEngine != m_LatestMinEngines.end() && !DekiPackageInstaller::ReleaseFitsThisEditor(minEngine->second))
        {
            continue;
        }
        ids.push_back(pkg.id);
    }
    return ids;
}

void PackageManagerPanel::UpdateAllPackages()
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }
    const std::string projectPath = project->GetPath();

    int updated = 0;
    bool dekiPackage = false;
    std::string failure;

    // By id, looked up again each time: an install can change the list.
    for (const std::string& id : PackagesToUpdate())
    {
        PackageEntry* pkg = nullptr;
        for (auto& candidate : m_PackageManager->GetPackages())
        {
            if (candidate.id == id)
            {
                pkg = &candidate;
                break;
            }
        }
        const auto latest = m_LatestVersions.find(id);
        if (!pkg || latest == m_LatestVersions.end())
        {
            continue;
        }

        const std::string shownName = pkg->displayName.empty() ? id : pkg->displayName;
        std::string whyNot;
        IPackageInstaller* installer = m_PackageManager->GetInstallerFor(*pkg, projectPath, whyNot);
        if (!installer)
        {
            failure = shownName + ": " + whyNot;
            continue;
        }

        bool ok = false;
        std::string message;
        m_PackageManager->InstallWithDependencies(projectPath, *pkg, latest->second, installer,
                                                  [&ok, &message](bool success, const std::string& msg)
                                                  {
                                                      ok = success;
                                                      message = msg;
                                                  });
        if (ok)
        {
            ++updated;
            dekiPackage = dekiPackage || installer->GetId() == PackageManager::kDekiInstallerId;
        }
        else
        {
            failure = shownName + ": " + message;
        }
    }

    m_SelectedPackage = nullptr;
    if (updated > 0)
    {
        AfterInstall(projectPath, dekiPackage);
    }
    m_NeedsRefresh = true;

    if (!failure.empty())
    {
        m_StatusMessage = Format(Tr("Update failed: %s"), failure);
        Toast::Push(Toast::Level::Error, Tr("Update all"), m_StatusMessage, 20.0f);
    }
    else
    {
        char text[96];
        std::snprintf(text, sizeof(text), Tr("Packages updated: %d"), updated);
        m_StatusMessage = text;
        Toast::Push(Toast::Level::Success, Tr("Update all"), m_StatusMessage);
    }
}

void PackageManagerPanel::DrawPackageList()
{
    auto& ui = EditorUI::Get();
    auto& packages = m_PackageManager->GetPackages();

    IPackageInstaller* installer = nullptr;
    if (auto* project = m_App->GetProject())
    {
        installer = m_PackageManager->GetInstallerForProject(project->GetPath());
    }

    auto isFromRegistry = [this](const PackageEntry& pkg, const std::string& registryName) -> bool
    {
        if (registryName == "Deki")
        {
            return m_LatestVersions.count(pkg.id) > 0 || pkg.packageType == PackageType::DekiPackage;
        }
        return pkg.registrySource == registryName;
    };

    // True when the search text or the filter dropdown hides the package.
    auto shouldSkip = [&](const PackageEntry& pkg) -> bool
    {
        if (m_SearchFilter[0] != '\0')
        {
            std::string searchLower = m_SearchFilter;
            std::transform(searchLower.begin(), searchLower.end(), searchLower.begin(), ::tolower);
            std::string nameLower = pkg.displayName;
            std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
            std::string fullNameLower = pkg.name;
            std::transform(fullNameLower.begin(), fullNameLower.end(), fullNameLower.begin(), ::tolower);
            if (nameLower.find(searchLower) == std::string::npos &&
                fullNameLower.find(searchLower) == std::string::npos)
            {
                return true;
            }
        }
        if (m_FilterMode == 1 && !pkg.isInstalled)
        {
            return true;
        }
        if (m_FilterMode == 2 && pkg.isInstalled)
        {
            return true;
        }
        if (m_FilterMode == 3 && !HasUpdateAvailable(pkg))
        {
            return true;
        }
        return false;
    };

    // Group header: a small, bold, dim label with a little space above.
    auto groupHeader = [&](const char* label)
    {
        // In by the cards' own inner padding, so the group's name and the
        // names under it share a left edge.
        const float cardPadding = m_App->Dpi(10.0f);
        ui.Spacing();
        ui.Indent(cardPadding);
        ui.PushBoldFont();
        TextCol(ui, Palette::Dim2, label);
        ui.PopFont();
        ui.Unindent(cardPadding);
    };

    // A running number per card, used as its ImGui id. Package ids are not
    // always unique (an installed package can have an empty id).
    int cardSeq = 0;

    // One package as a card: the display name, and a subtitle whose colour
    // shows install state (green installed, amber update, accent core
    // dependency, dim repo name when not installed).
    auto drawCard = [&](PackageEntry& pkg)
    {
        const bool isCoreDep = installer && installer->IsCoreDependency(pkg.name);
        const bool isSelected = (m_SelectedPackage == &pkg);

        std::string subtitle;
        ImVec4 subCol = Palette::Dim;
        if (pkg.isInstalled)
        {
            if (isCoreDep)
            {
                subtitle = Tr("Core dependency");
                subCol = Palette::Accent;
            }
            else if (HasUpdateAvailable(pkg))
            {
                subtitle = Tr("Update available");
                if (!pkg.installedVersion.empty())
                {
                    subtitle += "  \xc2\xb7  v" + pkg.installedVersion;
                }
                subCol = Palette::Amber;
            }
            else
            {
                subtitle = Tr("Installed");
                if (!pkg.installedVersion.empty())
                {
                    subtitle += "  \xc2\xb7  v" + pkg.installedVersion;
                }
                subCol = Palette::Green;
            }
        }
        else
        {
            subtitle = pkg.name;  // repo as owner/name, dim
        }

        std::string id = "##mod_" + std::to_string(cardSeq++);
        if (ui.SelectableCard(id.c_str(), pkg.displayName.c_str(), subtitle.empty() ? nullptr : subtitle.c_str(),
                              isSelected, Pack(subCol)))
        {
            OnPackageSelected(&pkg);
        }

        // The same state as an icon at the row's right edge, so the list can
        // be read at a glance: a tick when installed, an arrow when there is
        // an update, a download mark when it can be added.
        {
            const char* stateIcon = ICON_TI_DOWNLOAD;
            ImVec4 stateCol = Palette::Dim2;
            if (pkg.isInstalled)
            {
                const bool update = !isCoreDep && HasUpdateAvailable(pkg);
                stateIcon = update ? ICON_TI_CIRCLE_ARROW_UP : ICON_TI_CHECK;
                stateCol = subCol;
            }
            const ImVec2 rowMin = ImGui::GetItemRectMin();
            const ImVec2 rowMax = ImGui::GetItemRectMax();
            const ImVec2 iconSize = ImGui::CalcTextSize(stateIcon);
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(rowMax.x - iconSize.x - m_App->Dpi(12.0f), rowMin.y + (rowMax.y - rowMin.y - iconSize.y) * 0.5f),
                Pack(stateCol), stateIcon);
        }

        // Tooltip listing the installed packages that depend on this one.
        if (ui.IsItemHovered())
        {
            std::vector<std::string> parents;
            for (const auto& p : packages)
            {
                if (!p.isInstalled)
                {
                    continue;
                }
                for (const auto& req : p.requiredPackages)
                {
                    if (req == pkg.id)
                    {
                        parents.push_back(!p.displayName.empty() ? p.displayName : p.id);
                        break;
                    }
                }
            }
            if (!parents.empty())
            {
                std::string names;
                for (size_t n = 0; n < parents.size(); ++n)
                {
                    if (n)
                    {
                        names += ", ";
                    }
                    names += parents[n];
                }
                ui.SetTooltip(Format(Tr("Dependency of %s"), names).c_str());
            }
        }
    };

    // A group (header and cards) is drawn only when it has a visible package,
    // so an empty registry leaves no bare header.
    auto drawGroup = [&](const char* label, auto matches)
    {
        bool any = false;
        for (auto& pkg : packages)
        {
            if (shouldSkip(pkg))
            {
                continue;
            }
            if (!matches(pkg))
            {
                continue;
            }
            any = true;
            break;
        }
        if (!any)
        {
            return;
        }

        groupHeader(label);
        for (auto& pkg : packages)
        {
            if (shouldSkip(pkg))
            {
                continue;
            }
            if (!matches(pkg))
            {
                continue;
            }
            drawCard(pkg);
        }
    };

    // The built-in Deki registry, then each custom registry, then packages
    // added by hand. Custom-registry packages are DekiPackages too, so ones
    // with a registrySource are left out here: they are drawn once, in their
    // own registry's group.
    drawGroup(Tr("Deki Registry"),
              [&](const PackageEntry& pkg) { return isFromRegistry(pkg, "Deki") && pkg.registrySource.empty(); });

    for (const auto& reg : m_CustomRegistries)
    {
        drawGroup(reg.name.c_str(), [&](const PackageEntry& pkg) { return isFromRegistry(pkg, reg.name); });
    }

    drawGroup(Tr("Custom"),
              [&](const PackageEntry& pkg)
              {
                  if (isFromRegistry(pkg, "Deki"))
                  {
                      return false;
                  }
                  for (const auto& reg : m_CustomRegistries)
                  {
                      if (isFromRegistry(pkg, reg.name))
                      {
                          return false;
                      }
                  }
                  return true;
              });

    // A filter that hides every package says so, so the empty list does not
    // read as a failed load.
    if (cardSeq == 0 && m_FilterMode == 3 && m_SearchFilter[0] == '\0')
    {
        ui.Spacing();
        ui.Indent(m_App->Dpi(10.0f));
        TextCol(ui, Palette::Dim, Tr("Every package is up to date."));
        ui.Unindent(m_App->Dpi(10.0f));
    }
}

void PackageManagerPanel::DrawPackageDetails()
{
    auto& ui = EditorUI::Get();

    const float pad = m_App->Dpi(10.0f);
    ui.Indent(pad);
    ui.Spacing();

    // One left edge for the whole pane: where a section band puts its name
    // and its rows. The header, the buttons and the facts are moved in to it,
    // so nothing in the pane starts a few pixels left or right of the rest.
    const float aligned = DekiEditor::SectionAlignedCursorX() - ImGui::GetCursorPosX();
    ui.Indent(aligned);

    // Every line of text in the pane wraps short of its right edge, so a
    // narrow pane breaks a line instead of cutting it.
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - m_App->Dpi(16.0f));

    if (!m_SelectedPackage)
    {
        // An icon and one line, centred, so an empty pane reads as "pick
        // something" and not as a pane that failed to load.
        const char* hint = Tr("Select a package to view details.");
        const ImVec2 room = ImGui::GetContentRegionAvail();
        const float usable = room.x - m_App->Dpi(16.0f);
        auto centred = [&](const char* text)
        {
            const float width = ImGui::CalcTextSize(text).x;
            if (width < usable)
            {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (usable - width) * 0.5f);
            }
            ImGui::TextUnformatted(text);
        };
        Gap((std::max)(0.0f, room.y * 0.3f) / (std::max)(0.01f, m_App->Dpi(1.0f)));
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim2);
        // The icons live in the body font, so it is that one, enlarged.
        ImGui::PushFont(nullptr, ImGui::GetFontSize() * 2.2f);
        centred(ICON_TI_PACKAGE);
        ImGui::PopFont();
        ImGui::PopStyleColor();
        Gap(8.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
        centred(hint);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ui.Unindent(aligned);
        ui.Unindent(pad);
        return;
    }

    auto& pkg = *m_SelectedPackage;

    // A core dependency is managed automatically.
    bool isCoreDep = false;
    if (auto* project = m_App->GetProject())
    {
        if (auto* installer = m_PackageManager->GetInstallerForProject(project->GetPath()))
        {
            isCoreDep = installer->IsCoreDependency(pkg.name);
        }
    }

    // Header: the name large, the repo id dim, then what the package is for.
    // The description comes first because it is what decides an install.
    //
    // All of it wraps short of the pane's edge, which has no padding of its
    // own, so a narrow pane breaks a long name or sentence instead of cutting
    // it.
    const float wrapAt = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - m_App->Dpi(16.0f);
    ImGui::PushTextWrapPos(wrapAt);
    if (g_FontDisplay)
    {
        ImGui::PushFont(g_FontDisplay, Fonts::CssPx(g_FontDisplay, 20.0f));
    }
    ImGui::TextUnformatted(pkg.displayName.c_str());
    if (g_FontDisplay)
    {
        ImGui::PopFont();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
    ImGui::TextUnformatted(pkg.name.c_str());
    ImGui::PopStyleColor();

    if (!pkg.description.empty())
    {
        Gap(8.0f);
        ImGui::TextUnformatted(pkg.description.c_str());
    }
    ImGui::PopTextWrapPos();

    DrawPackageActions(pkg, isCoreDep);

    // The facts about the package as one table: a dim name in a fixed column
    // and its value beside it, wrapped under itself. One shape for every row,
    // so the eye finds a fact by its name.
    const float factColumn = m_App->Dpi(92.0f);
    bool anyFact = false;
    auto fact = [&](const char* name, const std::string& value, const ImVec4& colour)
    {
        if (value.empty())
        {
            return;
        }
        if (anyFact)
        {
            Gap(5.0f);
        }
        anyFact = true;
        const float rowX = ImGui::GetCursorPosX();
        TextCol(ui, Palette::Dim, name);
        ImGui::SameLine();
        ImGui::SetCursorPosX(rowX + factColumn);
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::TextUnformatted(value.c_str());
        ImGui::PopStyleColor();
    };
    const ImVec4 plain = ImGui::GetStyleColorVec4(ImGuiCol_Text);

    // Required packages, by the names the list shows.
    std::string needs;
    for (const auto& dep : pkg.requiredPackages)
    {
        std::string depName = dep;
        for (const auto& p : m_PackageManager->GetPackages())
        {
            if (p.id == dep && !p.displayName.empty())
            {
                depName = p.displayName;
                break;
            }
        }
        needs += (needs.empty() ? "" : ", ") + depName;
    }
    fact(Tr("Requires"), needs, plain);

    // The installed packages that depend on this one.
    std::string usedBy;
    for (const auto& p : m_PackageManager->GetPackages())
    {
        if (!p.isInstalled)
        {
            continue;
        }
        for (const auto& req : p.requiredPackages)
        {
            if (req == pkg.id)
            {
                usedBy += (usedBy.empty() ? "" : ", ") + (!p.displayName.empty() ? p.displayName : p.id);
                break;
            }
        }
    }
    fact(Tr("Used by"), usedBy, Palette::Accent);

    // Framework and builder, shown only when the package relies on the active
    // platform's framework (it declares dependencies under that framework's
    // key, or is one of its components). Otherwise they describe the project,
    // not the package.
    auto* project = m_App->GetProject();
    const PlatformConfig* config =
        project ? PlatformRegistry::Instance().GetPlatform(project->GetActivePlatformId()) : nullptr;

    bool packageUsesFramework = false;
    if (config)
    {
        if (pkg.packageType == PackageType::FrameworkComponent)
        {
            packageUsesFramework = true;
        }
        else if (m_PackageDetails.loaded)
        {
            auto it = m_PackageDetails.dependencies.find(config->framework);
            if (it != m_PackageDetails.dependencies.end() && !it->second.empty())
            {
                packageUsesFramework = true;
            }
        }
    }

    if (config && packageUsesFramework)
    {
        std::string frameworkDisplay = config->framework;
        if (!frameworkDisplay.empty())
        {
            frameworkDisplay[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(frameworkDisplay[0])));
        }
        fact(Tr("Framework"), frameworkDisplay, plain);

        if (ITargetBuilder* builder = BuilderRegistry::Instance().GetBuilderForPlatform(*config))
        {
            fact(Tr("Builder"), builder->GetName(), plain);
        }
    }

    // Who made it, and where it lives.
    fact(Tr("Author"), pkg.author, plain);
    fact(Tr("License"), pkg.license, plain);
    fact(Tr("URL"), pkg.url, Palette::Accent);

    if (anyFact)
    {
        Gap(12.0f);
    }

    // The sections draw their own bands from the pane's margin.
    ui.Unindent(aligned);

    DrawFeatures(pkg);

    // Package Info (installed Deki packages).
    if (m_PackageDetails.loaded)
    {
        DekiEditor::FullBleedSeparator();
        Gap(6.0f);

        if (DekiEditor::SchematicSectionBegin("Package Info"))
        {
            ui.Indent(aligned);

            char sources[64];
            snprintf(sources, sizeof(sources),
                     m_PackageDetails.sourceCount != 1 ? Tr("Sources: %d files") : Tr("Sources: %d file"),
                     static_cast<int>(m_PackageDetails.sourceCount));
            ui.Text(sources);

            if (!m_PackageDetails.linkDeps.empty())
            {
                std::string depsStr;
                for (size_t i = 0; i < m_PackageDetails.linkDeps.size(); i++)
                {
                    if (i)
                    {
                        depsStr += ", ";
                    }
                    depsStr += m_PackageDetails.linkDeps[i];
                }
                ui.Text(Format(Tr("Link Dependencies: %s"), depsStr).c_str());
            }

            Gap(8.0f);
            ui.Unindent(aligned);
            DekiEditor::SchematicSectionEnd();
        }

        if (!m_PackageDetails.dependencies.empty())
        {
            if (DekiEditor::SchematicSectionBegin("Platform Dependencies"))
            {
                ui.Indent(aligned);

                for (const auto& [platform, deps] : m_PackageDetails.dependencies)
                {
                    // The backend that claims this framework names it. A key no
                    // loaded backend claims ("default", or a framework whose
                    // package is not installed) is shown as is.
                    std::string platformLabel = platform;
                    if (ITargetBuilder* named = BuilderRegistry::Instance().GetBuilder(platform))
                    {
                        platformLabel = named->GetName();
                    }

                    if (ui.TreeNodeEx(platformLabel.c_str(), EditorUI::TreeDefaultOpen))
                    {
                        for (const auto& dep : deps)
                        {
                            ui.BulletText(dep.name.c_str());
                            if (!dep.version.empty())
                            {
                                ui.SameLine();
                                TextCol(ui, Palette::Dim, dep.version.c_str());
                            }
                            if (!dep.gitUrl.empty())
                            {
                                ui.SameLine();
                                TextCol(ui, Palette::Dim, "(git)");
                            }
                        }
                        ui.TreePop();
                    }
                }

                Gap(8.0f);
                ui.Unindent(aligned);
                DekiEditor::SchematicSectionEnd();
            }
        }
    }

    DekiEditor::FullBleedSeparator();
    Gap(6.0f);

    // Another version or a branch, for the few who need one. Closed while the
    // registry names a version, since the buttons at the top then cover the
    // usual cases; open when it names none, as this is then the only way in.
    if (!isCoreDep)
    {
        const bool registryNamesOne = !LatestVersionOf(pkg).empty();
        if (DekiEditor::SchematicSectionBegin("Other version", registryNamesOne ? 0 : ImGuiTreeNodeFlags_DefaultOpen))
        {
            ui.Indent(aligned);

            float fieldRoom = 0.0f;
            ui.GetContentRegionAvail(&fieldRoom, nullptr);
            fieldRoom = (std::max)(m_App->Dpi(60.0f), fieldRoom - m_App->Dpi(16.0f));

            Gap(6.0f);
            TextCol(ui, Palette::Dim, Tr("Install from"));
            Gap(3.0f);
            ui.SetNextItemWidth((std::min)(m_App->Dpi(160.0f), fieldRoom));
            // The combo translates its items.
            static constexpr const char* kVersionModes[] = { TrMark("Version"), TrMark("Branch") };
            ui.Combo("##versionMode", &m_VersionMode, kVersionModes, 2);

            Gap(10.0f);

            const char* hint = (m_VersionMode == 0) ? Tr("e.g. 1.2.7") : Tr("e.g. develop");
            TextCol(ui, Palette::Dim, (m_VersionMode == 0) ? Tr("Version") : Tr("Branch"));
            Gap(3.0f);
            ui.SetNextItemWidth((std::min)(m_App->Dpi(220.0f), fieldRoom));
            ui.InputTextWithHint("##version_input", hint, m_VersionInput, static_cast<int>(sizeof(m_VersionInput)));

            Gap(14.0f);

            const bool typed = (m_VersionInput[0] != '\0');
            if (!typed)
            {
                ui.BeginDisabled();
            }
            ui.PushButtonTextAlign(0.5f, 0.5f);
            if (ui.Button(TrLabel("Install this one"), (std::min)(m_App->Dpi(160.0f), fieldRoom), 0.0f))
            {
                OnInstallClicked();
            }
            ui.PopStyleVar();
            if (!typed)
            {
                ui.EndDisabled();
            }
            Gap(10.0f);

            ui.Unindent(aligned);
            DekiEditor::SchematicSectionEnd();
        }
    }

    // Editable: this project develops the package, not just uses it. Off
    // (the default) means the editor owns the directory: local edits are
    // stashed and the checkout goes back to the pinned version when the
    // window regains focus.
    if (pkg.isInstalled)
    {
        DekiEditor::FullBleedSeparator();
        Gap(6.0f);
        if (DekiEditor::SchematicSectionBegin("Development"))
        {
            ui.Indent(aligned);
            Gap(6.0f);
            bool editable = pkg.editable;
            const bool ticked = DekiEditor::SchematicCheckbox("##packageEditable", &editable);
            ui.SameLine();
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - m_App->Dpi(16.0f));
            ImGui::TextUnformatted(Tr("Editable (I am developing this package)"));
            ImGui::PopTextWrapPos();
            if (ticked)
            {
                pkg.editable = editable;
                if (auto* proj = m_App->GetProject())
                {
                    m_PackageManager->SavePackages(proj->GetPath());
                }
                if (editable)
                {
                    OnMarkedEditable(pkg);
                }
            }
            Gap(4.0f);
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - m_App->Dpi(16.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
            ImGui::TextUnformatted(pkg.editable ? Tr("Your changes here are left alone.")
                                                : Tr("Local changes here are stashed and reverted on focus."));
            ImGui::PopStyleColor();
            ImGui::PopTextWrapPos();
            Gap(10.0f);
            ui.Unindent(aligned);
            DekiEditor::SchematicSectionEnd();
        }
    }

    ImGui::PopTextWrapPos();
    ui.Unindent(pad);
}

void PackageManagerPanel::Gap(float cssPx) const
{
    ImGui::Dummy(ImVec2(0.0f, m_App->Dpi(cssPx)));
}

void PackageManagerPanel::StateChip(const std::string& text, const ImVec4& colour) const
{
    const ImVec2 textSize = ImGui::CalcTextSize(text.c_str());
    const ImVec2 padding(m_App->Dpi(10.0f), m_App->Dpi(4.0f));
    const ImVec2 size(textSize.x + padding.x * 2.0f, textSize.y + padding.y * 2.0f);

    // A pane too narrow for the chip gets the same words as plain text, which
    // wraps.
    if (size.x > ImGui::GetContentRegionAvail().x - m_App->Dpi(16.0f))
    {
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopStyleColor();
        return;
    }

    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + size.x, min.y + size.y);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(ImVec4(colour.x, colour.y, colour.z, 0.13f)),
                        size.y * 0.5f);
    draw->AddRect(min, max, ImGui::ColorConvertFloat4ToU32(ImVec4(colour.x, colour.y, colour.z, 0.40f)), size.y * 0.5f);
    draw->AddText(ImVec2(min.x + padding.x, min.y + padding.y), ImGui::ColorConvertFloat4ToU32(colour), text.c_str());
    ImGui::Dummy(size);
}

// A version as the panel shows it: "v1.2.0" for a release, and a branch or
// any other ref as it is.
static std::string VersionLabel(const std::string& version)
{
    if (!version.empty() && std::isdigit(static_cast<unsigned char>(version[0])))
    {
        return "v" + version;
    }
    return version;
}

std::string PackageManagerPanel::LatestVersionOf(const PackageEntry& pkg) const
{
    if (const auto it = m_LatestVersions.find(pkg.id); it != m_LatestVersions.end() && !it->second.empty())
    {
        return it->second;
    }
    if (!pkg.availableVersions.empty())
    {
        return pkg.availableVersions.front();
    }
    return {};
}

void PackageManagerPanel::InstallVersion(const std::string& version)
{
    m_VersionMode = 0;
    strncpy(m_VersionInput, version.c_str(), sizeof(m_VersionInput) - 1);
    m_VersionInput[sizeof(m_VersionInput) - 1] = '\0';
    OnInstallClicked();
}

void PackageManagerPanel::DrawPackageActions(PackageEntry& pkg, bool isCoreDep)
{
    auto& ui = EditorUI::Get();

    Gap(12.0f);

    const std::string latest = LatestVersionOf(pkg);
    const bool hasUpdate = HasUpdateAvailable(pkg);

    // Where the package stands, as a chip in the list's colours.
    if (isCoreDep)
    {
        std::string line = Tr("Core dependency (managed by editor)");
        if (!pkg.installedVersion.empty())
        {
            line += "  \xc2\xb7  " + VersionLabel(pkg.installedVersion);
        }
        StateChip(line, Palette::Accent);
        Gap(14.0f);
        DekiEditor::FullBleedSeparator();
        Gap(10.0f);
        return;
    }
    if (!pkg.isInstalled)
    {
        StateChip(Tr("Not installed"), Palette::Dim);
    }
    else if (hasUpdate)
    {
        char versions[192];
        std::snprintf(versions, sizeof(versions), Tr("Update available: %s to %s"),
                      VersionLabel(pkg.installedVersion).c_str(), VersionLabel(latest).c_str());
        StateChip(std::string(ICON_TI_CIRCLE_ARROW_UP) + "  " + versions, Palette::Amber);
    }
    else
    {
        std::string line = std::string(ICON_TI_CHECK) + "  " + Tr("Installed");
        if (!pkg.installedVersion.empty())
        {
            line += "  \xc2\xb7  " + VersionLabel(pkg.installedVersion);
        }
        StateChip(line, Palette::Green);
    }

    // Above the buttons: it decides whether to press one.
    // The registry carries the flag; the package's README says what is
    // unsettled.
    if (pkg.experimental)
    {
        Gap(8.0f);
        TextCol(ui, Palette::Amber, Tr("Experimental - its API and formats can change without a migration path."));
    }
    if (const auto replaced = m_ReplacedBy.find(pkg.id); replaced != m_ReplacedBy.end())
    {
        Gap(8.0f);
        if (replaced->second.empty())
        {
            TextCol(ui, Palette::Amber, Tr("Deprecated - it gets no more releases."));
        }
        else
        {
            char text[256];
            std::snprintf(text, sizeof(text), Tr("Deprecated - use %s instead. It gets no more releases."),
                          replaced->second.c_str());
            TextCol(ui, Palette::Amber, text);
        }
    }

    // The installer makes the same check, but only after cloning the
    // package; the registry already says which engine the package needs, so
    // warn before the download.
    if (const std::string problem = PackageCompatibilityProblem(pkg); !problem.empty())
    {
        Gap(8.0f);
        TextCol(ui, Palette::Red, Format(Tr("Not compatible. %s."), problem).c_str());
    }

    // No words ever sit against a button: the same clear space above the row
    // as below it.
    Gap(14.0f);

    // The buttons: tall, with an icon. Accent for the one to press; the one
    // that takes the package away is a dark red that brightens on hover.
    //
    // They never run past the pane: side by side while both fit, else one
    // under the other at the pane's width, so a narrow or docked panel never
    // hides one of them behind its edge.
    const float btnH = m_App->Dpi(32.0f);
    float room = 0.0f;
    ui.GetContentRegionAvail(&room, nullptr);
    room = (std::max)(m_App->Dpi(60.0f), room - m_App->Dpi(16.0f));
    const float gap = m_App->Dpi(8.0f);
    float primaryW = m_App->Dpi(190.0f);
    float removeW = m_App->Dpi(130.0f);
    const bool sideBySide = (primaryW + gap + removeW) <= room;
    if (!sideBySide)
    {
        primaryW = (std::min)(m_App->Dpi(320.0f), room);
        removeW = primaryW;
    }
    ui.PushButtonTextAlign(0.5f, 0.5f);
    // The theme's frame padding is taller than these buttons leave room for,
    // and a label that does not fit between the paddings is pinned to the top
    // one, which puts it below the middle. Without vertical padding the
    // alignment alone places it, dead centre.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0.0f));

    auto primaryButton = [&](const std::string& label, bool enabled) -> bool
    {
        if (!enabled)
        {
            ui.BeginDisabled();
        }
        ui.PushStyleColor(EditorUI::Col::Button, Pack(Palette::AccentDim));
        ui.PushStyleColor(EditorUI::Col::ButtonHovered, Pack(Palette::Accent));
        ui.PushStyleColor(EditorUI::Col::ButtonActive, Pack(Palette::Accent));
        const bool pressed = ui.Button(label.c_str(), primaryW, btnH);
        ui.PopStyleColor(3);
        if (!enabled)
        {
            ui.EndDisabled();
        }
        return pressed;
    };

    if (!pkg.isInstalled)
    {
        std::string label = std::string(ICON_TI_DOWNLOAD) + "  " + Tr("Install");
        if (!latest.empty())
        {
            label += " " + VersionLabel(latest);
        }
        label += "###packageInstall";
        if (primaryButton(label, !latest.empty()))
        {
            InstallVersion(latest);
        }
        if (latest.empty())
        {
            Gap(10.0f);
            TextCol(ui, Palette::Dim, Tr("Type a version or a branch below to install it."));
        }
    }
    else
    {
        if (hasUpdate)
        {
            const std::string label = std::string(ICON_TI_CIRCLE_ARROW_UP) + "  " +
                                      Format(Tr("Update to %s"), VersionLabel(latest)) + "###packageUpdate";
            if (primaryButton(label, true))
            {
                InstallVersion(latest);
            }
            if (sideBySide)
            {
                ui.SameLine(0.0f, gap);
            }
            else
            {
                Gap(4.0f);
            }
        }

        const ImVec4 red = Palette::Red;
        ui.PushStyleColor(EditorUI::Col::Button, Pack(ImVec4(red.x * 0.28f, red.y * 0.28f, red.z * 0.28f, 1.0f)));
        ui.PushStyleColor(EditorUI::Col::ButtonHovered,
                          Pack(ImVec4(red.x * 0.62f, red.y * 0.62f, red.z * 0.62f, 1.0f)));
        ui.PushStyleColor(EditorUI::Col::ButtonActive, Pack(ImVec4(red.x * 0.8f, red.y * 0.8f, red.z * 0.8f, 1.0f)));
        const std::string label = std::string(ICON_TI_TRASH) + "  " + Tr("Uninstall") + "###packageUninstall";
        if (ui.Button(label.c_str(), removeW, btnH))
        {
            OnRemoveClicked();
        }
        ui.PopStyleColor(3);
    }

    ImGui::PopStyleVar();
    ui.PopStyleVar();

    Gap(14.0f);
    DekiEditor::FullBleedSeparator();
    Gap(10.0f);
}

void PackageManagerPanel::DrawAddPackagePopup()
{
    auto& ui = EditorUI::Get();

    if (m_ShowAddPopup)
    {
        ui.OpenPopup(TrLabel("Add Package"));
    }

    // Centred over the viewport; fixed width, automatic height.
    float vx = 0.0f, vy = 0.0f, vw = 0.0f, vh = 0.0f;
    ui.GetMainViewportRect(&vx, &vy, &vw, &vh);
    ui.SetNextWindowPos(vx + vw * 0.5f, vy + vh * 0.5f, 0.5f, 0.5f);
    ui.SetNextWindowSize(m_App->Dpi(440.0f), 0.0f, false);
    ui.PushStyleVar(EditorUI::StyleVar::WindowPadding, m_App->Dpi(18.0f), m_App->Dpi(16.0f));

    if (ui.BeginPopupModal(TrLabel("Add Package"), &m_ShowAddPopup, EditorUI::WinNoSavedSettings))
    {
        ui.Text(Tr("Add a package from a GitHub repository."));
        ui.Spacing();
        Gap(8.0f);
        TextCol(ui, Palette::Dim, Tr("GitHub URL"));
        Gap(3.0f);

        float aw = 0.0f;
        ui.GetContentRegionAvail(&aw, nullptr);
        ui.SetNextItemWidth(aw);
        ui.InputTextWithHint("##url", "https://github.com/owner/repo", m_AddPackageUrl,
                             static_cast<int>(sizeof(m_AddPackageUrl)));

        ui.Spacing();
        ui.Spacing();

        float btnAvailW = 0.0f;
        ui.GetContentRegionAvail(&btnAvailW, nullptr);
        const float gap = m_App->Dpi(8.0f);
        const float btnW = (btnAvailW - gap) * 0.5f;

        ui.PushButtonTextAlign(0.5f, 0.5f);
        if (ui.Button(TrLabel("Cancel"), btnW, 0.0f))
        {
            m_ShowAddPopup = false;
            ui.CloseCurrentPopup();
        }
        ui.SameLine(0.0f, gap);
        ui.PushStyleColor(EditorUI::Col::Button, Pack(Palette::AccentDim));
        ui.PushStyleColor(EditorUI::Col::ButtonHovered, Pack(Palette::Accent));
        ui.PushStyleColor(EditorUI::Col::ButtonActive, Pack(Palette::Accent));
        if (ui.Button(TrLabel("Add"), btnW, 0.0f))
        {
            OnAddPackageConfirmed();
            if (!m_ShowAddPopup)  // cleared on success
            {
                ui.CloseCurrentPopup();
            }
        }
        ui.PopStyleColor(3);
        ui.PopStyleVar();  // ButtonTextAlign

        ui.EndPopup();
    }
    ui.PopStyleVar();  // WindowPadding
}

void PackageManagerPanel::RefreshPackages()
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }
    std::string projectPath = project->GetPath();

    m_PackageManager->LoadPackages(projectPath);
    LoadCustomRegistries(projectPath);
    m_SelectedPackage = nullptr;
    m_PackageDetails = {};
    m_VersionMode = 0;
    m_VersionInput[0] = '\0';
    m_StatusMessage.clear();
}

void PackageManagerPanel::OnMarkedEditable(const PackageEntry& pkg)
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }

    const std::filesystem::path dir =
        std::filesystem::path(GetPackagesDirectory(project->GetPath())) / DekiPackageInstaller::GetRepoName(pkg);

    if (!std::filesystem::exists(dir / ".git"))
    {
        return;
    }

    // An installed package is checked out at its tag, so HEAD is detached.
    // That suits a user of the package, but commits made there land on no
    // branch and are easy to lose. Put it on the default branch now, while the
    // tree still matches the tag.
    std::string out;
    if (DekiEditor::RunGit({ "-C", dir.string(), "symbolic-ref", "-q", "HEAD" }, out) == 0)
    {
        return;  // already on a branch
    }

    if (DekiEditor::RunGit({ "-C", dir.string(), "checkout", "master" }, out) != 0)
    {
        DekiEditor::Toast::Push(DekiEditor::Toast::Level::Warning, Tr("Editable package"),
                                Format(Tr("'%s' is on a detached HEAD; put it on a branch before committing, or your "
                                          "commits will land on no branch."),
                                       DekiPackageInstaller::GetRepoName(pkg)),
                                12.0f);
    }
}

void PackageManagerPanel::OnPackageSelected(PackageEntry* pkg)
{
    m_SelectedPackage = pkg;
    m_PackageDetails = {};
    m_VersionMode = 0;
    m_VersionInput[0] = '\0';

    // Pre-fill with the installed version, else the latest available one
    if (pkg && pkg->isInstalled && !pkg->installedVersion.empty())
    {
        strncpy(m_VersionInput, pkg->installedVersion.c_str(), sizeof(m_VersionInput) - 1);
        m_VersionInput[sizeof(m_VersionInput) - 1] = '\0';
    }
    else if (pkg && !pkg->availableVersions.empty())
    {
        strncpy(m_VersionInput, pkg->availableVersions[0].c_str(), sizeof(m_VersionInput) - 1);
        m_VersionInput[sizeof(m_VersionInput) - 1] = '\0';
    }

    // Details exist only for installed Deki packages
    if (pkg && pkg->isInstalled && pkg->packageType == PackageType::DekiPackage)
    {
        LoadPackageDetails(*pkg);
    }
}

void PackageManagerPanel::LoadPackageDetails(const PackageEntry& pkg)
{
    namespace fs = std::filesystem;

    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }

    fs::path packagesDir = fs::path(GetPackagesDirectory(project->GetPath()));
    if (!fs::exists(packagesDir))
    {
        return;
    }

    // Find the package directory by the id or name in its .deki-package.json
    fs::path packageDir;
    try
    {
        for (const auto& entry : fs::directory_iterator(packagesDir))
        {
            if (!entry.is_directory())
            {
                continue;
            }
            if (!fs::exists(entry.path() / "package.cmake"))
            {
                continue;
            }

            fs::path metaPath = entry.path() / ".deki-package.json";
            if (fs::exists(metaPath))
            {
                std::string metaId;
                std::string metaName;
                try
                {
                    std::ifstream metaFile(metaPath);
                    nlohmann::json meta = nlohmann::json::parse(metaFile, nullptr, true, true);
                    metaId = meta.value("id", "");
                    metaName = meta.value("name", "");
                }
                catch (const std::exception& e)
                {
                    DEKI_LOG_WARNING("PackageManagerPanel: could not parse %s: %s", metaPath.string().c_str(),
                                     e.what());
                }
                if ((!pkg.id.empty() && metaId == pkg.id) || metaName == pkg.name)
                {
                    packageDir = entry.path();
                    break;
                }
            }

            // Otherwise, a directory named after the repo
            std::string dirName = entry.path().filename().string();
            size_t slashPos = pkg.name.find('/');
            std::string repoName = (slashPos != std::string::npos) ? pkg.name.substr(slashPos + 1) : pkg.name;
            if (dirName == repoName)
            {
                packageDir = entry.path();
                break;
            }
        }
    }
    catch (const fs::filesystem_error&)
    {
        return;
    }

    if (packageDir.empty())
    {
        return;
    }

    // Count the package's .cpp files, leaving out editor/, generated/ and tests/
    try
    {
        for (auto& cppEntry : fs::recursive_directory_iterator(packageDir))
        {
            if (!cppEntry.is_regular_file())
            {
                continue;
            }
            if (cppEntry.path().extension() != ".cpp")
            {
                continue;
            }
            std::string rel = fs::relative(cppEntry.path(), packageDir).generic_string();
            if (rel.rfind("editor/", 0) == 0)
            {
                continue;
            }
            if (rel.rfind("generated/", 0) == 0)
            {
                continue;
            }
            if (rel.rfind("tests/", 0) == 0)
            {
                continue;
            }
            m_PackageDetails.sourceCount++;
        }
    }
    catch (const fs::filesystem_error&)
    {
    }

    // Link dependencies: the PACKAGE_LINK_DEPS list in package.cmake
    fs::path packageCmake = packageDir / "package.cmake";
    if (fs::exists(packageCmake))
    {
        std::ifstream file(packageCmake);
        std::string line;
        bool inLinkDeps = false;

        while (std::getline(file, line))
        {
            if (!inLinkDeps && line.find("set(PACKAGE_LINK_DEPS") != std::string::npos)
            {
                inLinkDeps = true;
                // Tokens on the set( line itself
                static constexpr std::string_view kListName = "PACKAGE_LINK_DEPS";
                size_t start = line.find(kListName) + kListName.size();
                std::string rest = line.substr(start);
                std::istringstream iss(rest);
                std::string token;
                while (iss >> token)
                {
                    if (token == ")" || token.front() == ')')
                    {
                        break;
                    }
                    if (!token.empty() && token.back() == ')')
                    {
                        token.pop_back();
                        if (!token.empty())
                        {
                            m_PackageDetails.linkDeps.push_back(token);
                        }
                        break;
                    }
                    m_PackageDetails.linkDeps.push_back(token);
                }
                if (line.find(')') != std::string::npos)
                {
                    inLinkDeps = false;
                }
                continue;
            }
            if (inLinkDeps)
            {
                if (line.find(')') != std::string::npos)
                {
                    inLinkDeps = false;
                    continue;
                }
                std::string trimmed = line;
                size_t first = trimmed.find_first_not_of(" \t");
                if (first != std::string::npos)
                {
                    std::string token = trimmed.substr(first);
                    size_t end = token.find_first_of(" \t)");
                    if (end != std::string::npos)
                    {
                        token = token.substr(0, end);
                    }
                    if (!token.empty() && token[0] != '#')
                    {
                        m_PackageDetails.linkDeps.push_back(token);
                    }
                }
                continue;
            }
        }
    }

    // Dependencies per framework from .deki-package.json, by a simple text scan
    fs::path metaPath = packageDir / ".deki-package.json";
    if (fs::exists(metaPath))
    {
        std::ifstream metaFile(metaPath);
        std::string content((std::istreambuf_iterator<char>(metaFile)), std::istreambuf_iterator<char>());

        size_t pdPos = content.find("\"dependencies\"");
        if (pdPos != std::string::npos)
        {
            // The "dependencies" object, up to its matching closing brace
            size_t outerStart = content.find('{', pdPos);
            if (outerStart != std::string::npos)
            {
                int depth = 1;
                size_t outerEnd = outerStart + 1;
                while (outerEnd < content.size() && depth > 0)
                {
                    if (content[outerEnd] == '{')
                    {
                        depth++;
                    }
                    else if (content[outerEnd] == '}')
                    {
                        depth--;
                    }
                    if (depth > 0)
                    {
                        outerEnd++;
                    }
                }

                std::string pdContent = content.substr(outerStart, outerEnd - outerStart + 1);

                // Each framework key: a quoted string followed by an array
                size_t searchPos = 0;
                while (true)
                {
                    size_t keyStart = pdContent.find('"', searchPos);
                    if (keyStart == std::string::npos)
                    {
                        break;
                    }
                    size_t keyEnd = pdContent.find('"', keyStart + 1);
                    if (keyEnd == std::string::npos)
                    {
                        break;
                    }

                    std::string platform = pdContent.substr(keyStart + 1, keyEnd - keyStart - 1);
                    searchPos = keyEnd + 1;

                    size_t arrStart = pdContent.find('[', searchPos);
                    if (arrStart == std::string::npos)
                    {
                        break;
                    }
                    size_t arrEnd = pdContent.find(']', arrStart);
                    if (arrEnd == std::string::npos)
                    {
                        break;
                    }
                    searchPos = arrEnd + 1;

                    std::string arrContent = pdContent.substr(arrStart, arrEnd - arrStart + 1);

                    // Each dependency object in the array
                    size_t objSearch = 0;
                    while (true)
                    {
                        size_t objStart = arrContent.find('{', objSearch);
                        if (objStart == std::string::npos)
                        {
                            break;
                        }
                        size_t objEnd = arrContent.find('}', objStart);
                        if (objEnd == std::string::npos)
                        {
                            break;
                        }
                        objSearch = objEnd + 1;

                        std::string obj = arrContent.substr(objStart, objEnd - objStart + 1);

                        auto extractField = [&obj](const std::string& key) -> std::string
                        {
                            std::string needle = "\"" + key + "\"";
                            size_t pos = obj.find(needle);
                            if (pos == std::string::npos)
                            {
                                return "";
                            }
                            pos = obj.find(':', pos + needle.size());
                            if (pos == std::string::npos)
                            {
                                return "";
                            }
                            pos = obj.find('"', pos + 1);
                            if (pos == std::string::npos)
                            {
                                return "";
                            }
                            pos++;
                            size_t end = obj.find('"', pos);
                            if (end == std::string::npos)
                            {
                                return "";
                            }
                            return obj.substr(pos, end - pos);
                        };

                        DependencyInfo dep;
                        dep.name = extractField("name");
                        dep.version = extractField("version");
                        dep.gitUrl = extractField("git");

                        if (!dep.name.empty())
                        {
                            m_PackageDetails.dependencies[platform].push_back(dep);
                        }
                    }
                }
            }
        }
    }

    // Framework keys missing from .deki-package.json come from the source
    // package.json. .deki-package.json is generated at build time, so a package
    // installed but not yet built would otherwise show no framework.
    fs::path pkgJsonPath = packageDir / "package.json";
    if (fs::exists(pkgJsonPath))
    {
        try
        {
            std::ifstream modJsonFile(pkgJsonPath);
            nlohmann::json mj;
            modJsonFile >> mj;

            if (mj.contains("dependencies") && mj["dependencies"].is_object())
            {
                for (auto& [platform, deps] : mj["dependencies"].items())
                {
                    // .deki-package.json wins where both have the key
                    if (m_PackageDetails.dependencies.count(platform))
                    {
                        continue;
                    }
                    if (!deps.is_array())
                    {
                        continue;
                    }

                    for (const auto& entry : deps)
                    {
                        DependencyInfo dep;
                        if (entry.is_string())
                        {
                            // String form, e.g. "espidf": ["driver", "esp_timer"]
                            dep.name = entry.get<std::string>();
                        }
                        else if (entry.is_object())
                        {
                            // Object form, e.g. {"name":"LovyanGFX","version":"1.2.19","git":"..."}
                            dep.name = entry.value("name", "");
                            dep.version = entry.value("version", "");
                            dep.gitUrl = entry.value("git", "");
                        }
                        if (!dep.name.empty())
                        {
                            m_PackageDetails.dependencies[platform].push_back(dep);
                        }
                    }
                }
            }
        }
        catch (const nlohmann::json::exception&)
        {
            // A malformed package.json adds nothing
        }
    }

    m_PackageDetails.loaded = true;
}

void PackageManagerPanel::OnInstallClicked()
{
    if (!m_SelectedPackage || m_VersionInput[0] == '\0')
    {
        return;
    }

    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }
    std::string projectPath = project->GetPath();

    std::string whyNot;
    IPackageInstaller* installer = m_PackageManager->GetInstallerFor(*m_SelectedPackage, projectPath, whyNot);
    if (!installer)
    {
        m_StatusMessage = whyNot;
        return;
    }

    // In branch mode the version carries a "branch:" prefix
    std::string version;
    if (m_VersionMode == 1)
    {
        version = "branch:" + std::string(m_VersionInput);
    }
    else
    {
        version = m_VersionInput;
    }

    const bool dekiPackage = (installer->GetId() == PackageManager::kDekiInstallerId);

    // The result goes to a toast as well: the line in the panel is cleared
    // by the refresh that follows a successful install.
    const std::string shownName = m_SelectedPackage->displayName;
    // Taken now: the entry can be gone, and the pointer stale, by the refresh.
    m_ReselectId = m_SelectedPackage->id;

    m_PackageManager->InstallWithDependencies(
        projectPath, *m_SelectedPackage, version, installer,
        [this, dekiPackage, shownName](bool success, const std::string& message)
        {
            if (success)
            {
                m_StatusMessage = Tr("Installed successfully");
                Toast::Push(Toast::Level::Success, shownName.c_str(), Tr("Installed successfully"));
                m_NeedsRefresh = true;

                if (auto* proj = m_App->GetProject())
                {
                    m_PackageManager->SavePackages(proj->GetPath());

                    // The package may offer boards: list them now
                    DekiEditor::ReloadProjectPlatforms(proj->GetPath());

                    // A Deki package: delete CMakeLists.txt so it is
                    // regenerated, and rebuild
                    if (dekiPackage)
                    {
                        namespace fs = std::filesystem;
                        std::string path = proj->GetPath();
                        fs::path cmakePath = fs::path(path) / "CMakeLists.txt";
                        std::error_code ec;
                        fs::remove(cmakePath, ec);

                        // Forced, since the file timestamps may not show a
                        // change
                        if (auto* hotReload = m_App->GetHotReloadService())
                        {
                            hotReload->ForceNextBuild();
                            hotReload->RequestBuildCheck(path);
                        }
                    }
                }
            }
            else
            {
                m_StatusMessage = Format(Tr("Install failed: %s"), message);
                Toast::Push(Toast::Level::Error, shownName.c_str(), m_StatusMessage, 20.0f);
            }
        });
}

void PackageManagerPanel::OnRemoveClicked()
{
    if (!m_SelectedPackage)
    {
        return;
    }

    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }
    std::string projectPath = project->GetPath();

    std::string whyNot;
    IPackageInstaller* installer = m_PackageManager->GetInstallerFor(*m_SelectedPackage, projectPath, whyNot);
    if (!installer)
    {
        m_StatusMessage = whyNot;
        return;
    }

    const std::string shownName = m_SelectedPackage->displayName;
    // Taken now: the entry can be gone, and the pointer stale, by the refresh.
    m_ReselectId = m_SelectedPackage->id;

    m_PackageManager->RemoveWithOrphans(
        projectPath, *m_SelectedPackage, installer,
        [this, shownName](bool success, const std::string& message)
        {
            if (success)
            {
                m_StatusMessage = Tr("Removed successfully");
                Toast::Push(Toast::Level::Success, shownName.c_str(), Tr("Removed successfully"));
                m_NeedsRefresh = true;

                // Save, then regenerate CMakeLists.txt and rebuild
                if (auto* proj = m_App->GetProject())
                {
                    m_PackageManager->SavePackages(proj->GetPath());

                    // Boards only that package offered go with it
                    DekiEditor::ReloadProjectPlatforms(proj->GetPath());

                    namespace fs = std::filesystem;
                    std::string path = proj->GetPath();
                    fs::path cmakePath = fs::path(path) / "CMakeLists.txt";
                    std::error_code ec;
                    fs::remove(cmakePath, ec);

                    if (auto* hotReload = m_App->GetHotReloadService())
                    {
                        hotReload->ForceNextBuild();
                        hotReload->RequestBuildCheck(path);
                    }
                }
            }
            else
            {
                m_StatusMessage = Format(Tr("Remove failed: %s"), message);
                Toast::Push(Toast::Level::Error, shownName.c_str(), m_StatusMessage, 20.0f);
            }
        });
}

void PackageManagerPanel::OnAddPackageConfirmed()
{
    if (m_AddPackageUrl[0] == '\0')
    {
        return;
    }

    PackageEntry info;
    if (m_PackageManager->AddPackageFromUrl(m_AddPackageUrl, info))
    {
        m_ShowAddPopup = false;
        m_SelectedPackage = nullptr;

        for (auto& pkg : m_PackageManager->GetPackages())
        {
            if (pkg.id == info.id)
            {
                m_PackageManager->ResolveDependencies(pkg);
                break;
            }
        }

        if (auto* proj = m_App->GetProject())
        {
            m_PackageManager->SavePackages(proj->GetPath());
        }

        // Select the new package
        auto& packages = m_PackageManager->GetPackages();
        for (auto& pkg : packages)
        {
            if (pkg.id == info.id)
            {
                OnPackageSelected(&pkg);
                break;
            }
        }

        m_StatusMessage = Tr("Package added");
    }
    else
    {
        m_StatusMessage = Tr("Failed to parse URL");
    }
}

void PackageManagerPanel::ScanProjectForPackageUsage()
{
    // The next GetRequiredBuildDefines() rescans; this only forgets the last plan.
    m_StripPlanValid = false;
}

void PackageManagerPanel::FetchRegistryIndex(bool forceRefresh)
{
    auto* registry = m_PackageManager->GetRegistrySource();
    if (!registry)
    {
        return;
    }

    m_RegistryFetching = true;
    registry->FetchIndex(
        [this](bool success, const std::vector<RegistryPackageEntry>& packages)
        {
            // May run on the registry's fetch thread; the package list and the
            // panel's state may only be touched on the main thread.
            m_PackageManager->PostToMainThread(
                [this, success, packages]()
                {
                    if (success)
                    {
                        m_LatestVersions.clear();
                        m_LatestMinEngines.clear();
                        m_ReplacedBy.clear();
                        for (const auto& entry : packages)
                        {
                            m_LatestVersions[entry.id] = entry.latest;
                            m_LatestMinEngines[entry.id] = entry.minEngine;
                            // Deprecated: not offered. A project that has it
                            // still lists it, from its own manifest.
                            if (entry.deprecated)
                            {
                                m_ReplacedBy[entry.id] = entry.replacedBy;
                                continue;
                            }

                            // Each registry package is listed as available
                            PackageEntry pkg;
                            pkg.id = entry.id;
                            pkg.name = entry.id;
                            pkg.displayName = entry.displayName;
                            pkg.description = entry.description;
                            pkg.experimental = entry.experimental;
                            pkg.minEngine = entry.minEngine;
                            pkg.url = "https://github.com/" + entry.repo;
                            pkg.source = PackageSourceType::Custom;
                            pkg.packageType = PackageType::DekiPackage;
                            pkg.isInstalled = false;
                            pkg.availableVersions = { entry.latest };
                            pkg.requiredPackages = entry.requiredPackages;
                            m_PackageManager->AddPackageIfNew(pkg);
                        }
                    }
                    m_RegistryFetching = false;
                });
        },
        forceRefresh);
}

bool PackageManagerPanel::HasUpdateAvailable(const PackageEntry& pkg) const
{
    if (!pkg.isInstalled || pkg.installedVersion.empty())
    {
        return false;
    }

    auto it = m_LatestVersions.find(pkg.id);
    if (it == m_LatestVersions.end())
    {
        return false;
    }

    return it->second != pkg.installedVersion;
}

// ── Headless entry points (MCP automation) ───────────────────────────────────

bool PackageManagerPanel::RefreshPackagesBlocking(int timeoutSeconds)
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        return false;
    }
    const std::string projectPath = project->GetPath();

    m_PackageManager->LoadPackages(projectPath);
    LoadCustomRegistries(projectPath);

    auto* registry = m_PackageManager->GetRegistrySource();
    if (!registry)
    {
        return false;
    }

    // FetchIndex answers inline on a cache hit and on a detached thread
    // otherwise, so the result comes back through a shared promise: captured
    // locals may be gone by the time it fires.
    auto promise = std::make_shared<std::promise<std::vector<RegistryPackageEntry>>>();
    auto future = promise->get_future();
    registry->FetchIndex([promise](bool ok, const std::vector<RegistryPackageEntry>& mods)
                         { promise->set_value(ok ? mods : std::vector<RegistryPackageEntry>{}); },
                         /*forceRefresh*/ false);

    if (future.wait_for(std::chrono::seconds(timeoutSeconds)) != std::future_status::ready)
    {
        return false;
    }

    const auto packages = future.get();
    m_LatestVersions.clear();
    m_LatestMinEngines.clear();
    m_ReplacedBy.clear();
    for (const auto& entry : packages)
    {
        m_LatestVersions[entry.id] = entry.latest;
        m_LatestMinEngines[entry.id] = entry.minEngine;
        // Deprecated: not offered. A project that has it still lists it.
        if (entry.deprecated)
        {
            m_ReplacedBy[entry.id] = entry.replacedBy;
            continue;
        }

        PackageEntry pkg;
        pkg.id = entry.id;
        pkg.name = entry.id;
        pkg.displayName = entry.displayName;
        pkg.description = entry.description;
        pkg.experimental = entry.experimental;
        pkg.minEngine = entry.minEngine;
        pkg.url = "https://github.com/" + entry.repo;
        pkg.source = PackageSourceType::Custom;
        pkg.packageType = PackageType::DekiPackage;
        pkg.isInstalled = false;
        pkg.availableVersions = { entry.latest };
        pkg.requiredPackages = entry.requiredPackages;
        m_PackageManager->AddPackageIfNew(pkg);
    }
    m_RegistryFetchedOnce = true;

    m_PackageManager->RefreshInstalledStatus(projectPath);
    return !packages.empty();
}

const std::vector<PackageEntry>& PackageManagerPanel::GetPackages()
{
    if (auto* project = m_App->GetProject())
    {
        m_PackageManager->RefreshInstalledStatus(project->GetPath());
    }
    return m_PackageManager->GetPackages();
}

bool PackageManagerPanel::InstallPackageById(const std::string& id, const std::string& version, std::string& outMessage)
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        outMessage = "No project open";
        return false;
    }
    const std::string projectPath = project->GetPath();

    PackageEntry* pkg = nullptr;
    for (auto& p : m_PackageManager->GetPackages())
    {
        if (p.id == id || p.name == id || p.displayName == id)
        {
            pkg = &p;
            break;
        }
    }
    if (!pkg)
    {
        outMessage = "Package '" + id + "' not found in the registry - call refresh first";
        return false;
    }

    if (pkg->isInstalled)
    {
        // Already here; what it needs may not be, after an install that
        // stopped short. Asking again installs that.
        outMessage = "Already installed (" + pkg->installedVersion + ")";
        const PackageEntry here = *pkg;  // a copy: resolving may move the list
        m_PackageManager->ResolveDependencies(here);
        const std::vector<std::string> added = m_PackageManager->InstallMissingDependencies(
            projectPath, m_PackageManager->GetInstallerById(PackageManager::kDekiInstallerId));
        if (added.empty())
        {
            return true;
        }
        std::string names;
        for (const std::string& name : added)
        {
            names += (names.empty() ? "" : ", ") + name;
        }
        outMessage += "; installed what it needs that was missing: " + names;
        AfterInstall(projectPath, true);
        return true;
    }

    std::string useVersion = version;
    if (useVersion.empty())
    {
        useVersion = pkg->availableVersions.empty() ? "main" : pkg->availableVersions[0];
    }

    std::string whyNot;
    IPackageInstaller* installer = m_PackageManager->GetInstallerFor(*pkg, projectPath, whyNot);
    if (!installer)
    {
        outMessage = whyNot;
        return false;
    }

    bool ok = false;
    std::string message;
    m_PackageManager->InstallWithDependencies(projectPath, *pkg, useVersion, installer,
                                              [&ok, &message](bool success, const std::string& msg)
                                              {
                                                  ok = success;
                                                  message = msg;
                                              });

    if (!ok)
    {
        outMessage = message.empty() ? "Install failed" : message;
        return false;
    }

    AfterInstall(projectPath, installer->GetId() == PackageManager::kDekiInstallerId);
    outMessage = "Installed " + id + " @ " + useVersion;
    return true;
}

bool PackageManagerPanel::UpdateToThisEditorsRelease(const std::string& id, std::string& outMessage)
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        outMessage = "No project open";
        return false;
    }
    const std::string projectPath = project->GetPath();
    if (!RefreshPackagesBlocking(30))
    {
        outMessage = "the package registry could not be reached; try again from the Package Manager";
        return false;
    }

    PackageEntry* pkg = nullptr;
    for (auto& p : m_PackageManager->GetPackages())
    {
        if (p.id == id || p.name == id)
        {
            pkg = &p;
            break;
        }
    }
    if (!pkg || pkg->availableVersions.empty())
    {
        outMessage = "the registry does not list " + id;
        return false;
    }
    // The registry's latest release and what it needs: an installed
    // package's entry carries the minEngine of the version it has.
    const auto latest = m_LatestVersions.find(pkg->id);
    const std::string version = latest != m_LatestVersions.end() ? latest->second : pkg->availableVersions[0];
    const auto latestMin = m_LatestMinEngines.find(pkg->id);
    const std::string minEngine = latestMin != m_LatestMinEngines.end() ? latestMin->second : pkg->minEngine;
    if (!DekiPackageInstaller::ReleaseFitsThisEditor(minEngine))
    {
        outMessage = "the registry has no release of " + id + " for this editor yet (its latest, " + version +
                     ", needs engine " + (minEngine.empty() ? std::string("?") : minEngine) + "; this editor has " +
                     DEKI_ENGINE_VERSION + ")";
        return false;
    }

    std::string whyNot;
    IPackageInstaller* installer = m_PackageManager->GetInstallerFor(*pkg, projectPath, whyNot);
    if (!installer)
    {
        outMessage = whyNot;
        return false;
    }
    bool ok = false;
    std::string message;
    m_PackageManager->InstallWithDependencies(projectPath, *pkg, version, installer,
                                              [&ok, &message](bool success, const std::string& msg)
                                              {
                                                  ok = success;
                                                  message = msg;
                                              });
    if (!ok)
    {
        outMessage = message.empty() ? "the update failed" : message;
        return false;
    }
    AfterInstall(projectPath, installer->GetId() == PackageManager::kDekiInstallerId);
    outMessage = "updated " + id + " to " + version;
    return true;
}

void PackageManagerPanel::AfterInstall(const std::string& projectPath, bool dekiPackage)
{
    // Install() does not set isInstalled on the entry; the panel picks that up
    // on its next refresh. Automation saves at once, so re-scan first, or the
    // package just installed is saved as not wanted.
    m_PackageManager->RefreshInstalledStatus(projectPath);
    m_PackageManager->SavePackages(projectPath);
    m_NeedsRefresh = true;
    DekiEditor::ReloadProjectPlatforms(projectPath);

    // A Deki package changes the generated build, so delete CMakeLists.txt to
    // have it regenerated, and force a rebuild regardless of file timestamps.
    if (dekiPackage)
    {
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path(projectPath) / "CMakeLists.txt", ec);
        if (auto* hotReload = m_App->GetHotReloadService())
        {
            hotReload->ForceNextBuild();
            hotReload->RequestBuildCheck(projectPath);
        }
    }
}

std::vector<std::string> PackageManagerPanel::GetRequiredBuildDefines(const std::string& targetPlatformId) const
{
    // The stripper decides what a device build defines (services/FeatureResolver).
    // The plan is kept so the details view can show what happens to each feature.
    //
    // The target must be passed here too, not only in the headless path: builds
    // from the editor go through here, and without it another platform's boot
    // scene would decide what this one compiles.
    auto* project = m_App->GetProject();
    if (!project)
    {
        return { "DEKI_PACKAGE_FEATURES_CONFIGURED" };
    }
    m_StripPlan = ComputeStripPlan(project->GetPath(), targetPlatformId);
    m_StripPlanValid = true;
    m_StripPlanPlatform = targetPlatformId;
    return m_StripPlan.defines;
}

// The selected package's features and what a device build does with each.
// A required feature is shown with no choice; the rest take Auto (the scan
// decides), On (pinned, for a component a script creates where the scan
// cannot see it) or Off.
void PackageManagerPanel::DrawFeatures(const PackageEntry& pkg)
{
    auto* project = m_App->GetProject();
    if (!project)
    {
        return;
    }
    // The details view shows what the active target would do, so a plan made
    // for another target is stale even when the project has not changed.
    const std::string& activePlatform = project->GetActivePlatformId();
    if (!m_StripPlanValid || m_StripSettingsProject != project->GetPath() || m_StripPlanPlatform != activePlatform)
    {
        m_StripSettings = BuildStripSettings::Load(project->GetPath());
        m_StripSettingsProject = project->GetPath();
        m_StripPlan = ComputeStripPlan(project->GetPath(), activePlatform);
        m_StripPlanValid = true;
        m_StripPlanPlatform = activePlatform;
    }

    // The descriptor's own id can differ from the registry id the panel uses
    // (deki-tiledmap in deki-tiledmapeditor-integration); match either.
    std::vector<const FeatureDecision*> rows;
    for (const auto& d : m_StripPlan.features)
    {
        if (d.packageId == pkg.id || d.packageDir == pkg.id || d.packageDir == pkg.name)
        {
            rows.push_back(&d);
        }
    }
    if (rows.empty())
    {
        return;
    }

    auto& ui = EditorUI::Get();
    DekiEditor::FullBleedSeparator();
    Gap(6.0f);
    if (!DekiEditor::SchematicSectionBegin("Features in device builds"))
    {
        return;
    }
    const float aligned = DekiEditor::SectionAlignedCursorX() - ImGui::GetCursorPosX();
    ui.Indent(aligned);
    Gap(4.0f);

    float room = 0.0f;
    ui.GetContentRegionAvail(&room, nullptr);
    room = (std::max)(m_App->Dpi(80.0f), room - m_App->Dpi(16.0f));

    // What the section is for, and how much of the package a device gets.
    int included = 0;
    for (const FeatureDecision* d : rows)
    {
        if (d->on)
        {
            ++included;
        }
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + room);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
    ImGui::TextUnformatted(
        Tr("A device build leaves out the features your project does not use, to stay small. Automatic decides "
           "for you."));
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    Gap(6.0f);
    {
        char summary[96];
        std::snprintf(summary, sizeof(summary), Tr("%d of %d included"), included, static_cast<int>(rows.size()));
        ui.Text(summary);
    }
    Gap(8.0f);

    // One row per feature, as a table: a mark and the name, what happens to
    // it in plain words, and the choice at the right edge. The columns are
    // sized from the content, so the names line up and so do the choices.
    static constexpr const char* kModes[] = { TrMark("Automatic"), TrMark("Always include"), TrMark("Never include") };
    float choiceWidth = 0.0f;
    for (const char* mode : kModes)
    {
        choiceWidth = (std::max)(choiceWidth, SchematicToolbarComboWidth(Tr(mode)));
    }
    const float markWidth = ImGui::CalcTextSize(ICON_TI_CIRCLE_CHECK).x + m_App->Dpi(8.0f);
    const float columnGap = m_App->Dpi(18.0f);
    float nameWidth = 0.0f;
    float wordsWidth = 0.0f;
    for (const FeatureDecision* d : rows)
    {
        nameWidth = (std::max)(nameWidth, ImGui::CalcTextSize(d->displayName.c_str()).x);
        wordsWidth = (std::max)(wordsWidth, ImGui::CalcTextSize(Tr(FeatureStateWords(d->state))).x);
    }
    const float nameColumn = markWidth + nameWidth + columnGap;
    // Three columns while they fit. Less room: the words go under the name
    // and the choice stays at the right. Less still: the choice goes under
    // the words.
    const bool wide = nameColumn + wordsWidth + columnGap + choiceWidth <= room;
    const bool choiceBeside = wide || (nameColumn + choiceWidth <= room);

    bool changed = false;
    bool first = true;
    for (const FeatureDecision* d : rows)
    {
        ImGui::PushID(d->featureId.c_str());
        if (!first)
        {
            Gap(wide ? 2.0f : 8.0f);
        }
        first = false;

        const float rowX = ImGui::GetCursorPosX();
        const float rowY = ImGui::GetCursorPosY();
        const ImVec4 stateColour = d->on ? Palette::Green : Palette::Dim;
        const ImVec4 plain = ImGui::GetStyleColorVec4(ImGuiCol_Text);

        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, stateColour);
        ImGui::TextUnformatted(d->on ? ICON_TI_CIRCLE_CHECK : ICON_TI_CIRCLE_MINUS);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::SetCursorPosX(rowX + markWidth);
        ImGui::PushStyleColor(ImGuiCol_Text, d->on ? plain : Palette::Dim);
        ImGui::TextUnformatted(d->displayName.c_str());
        ImGui::PopStyleColor();
        bool hovered = ImGui::IsItemHovered();

        // A feature the package cannot go without has no choice to offer.
        auto choice = [&]()
        {
            if (!d->offered)
            {
                return;
            }
            const std::string ov = m_StripSettings.Override(d->packageId, d->featureId);
            int index = ov == "on" ? 1 : (ov == "off" ? 2 : 0);
            ImGui::SetNextItemWidth((std::min)(choiceWidth, room - markWidth));
            if (SchematicCombo("##mode", &index, kModes, 3))
            {
                m_StripSettings.SetOverride(d->packageId, d->featureId, index == 1 ? "on" : (index == 2 ? "off" : ""));
                changed = true;
            }
        };
        auto words = [&]()
        {
            ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
            ImGui::TextUnformatted(Tr(FeatureStateWords(d->state)));
            ImGui::PopStyleColor();
            hovered = hovered || ImGui::IsItemHovered();
        };

        if (wide)
        {
            ImGui::SameLine();
            ImGui::SetCursorPosX(rowX + nameColumn);
            words();
            ImGui::SameLine();
            ImGui::SetCursorPosX(rowX + room - choiceWidth);
            choice();
        }
        else if (choiceBeside)
        {
            // The choice at the right of the name's line, then the words on a
            // line of their own under the name.
            ImGui::SameLine();
            ImGui::SetCursorPos(ImVec2(rowX + room - choiceWidth, rowY));
            choice();
            ImGui::SetCursorPosX(rowX + markWidth);
            words();
        }
        else
        {
            ImGui::SetCursorPosX(rowX + markWidth);
            words();
            Gap(2.0f);
            ImGui::SetCursorPosX(rowX + markWidth);
            choice();
        }
        if (hovered && !d->reason.empty())
        {
            DekiEditor::Tooltip("%s", d->reason.c_str());
        }

        // Packages this feature needs that installing its package does not
        // bring in; the board or project that uses the feature brings them.
        // Each on its own line under the name.
        for (const auto& dep : d->requiredPackages)
        {
            bool installed = false;
            std::string depName = dep;
            for (const auto& p : m_PackageManager->GetPackages())
            {
                if (p.id == dep)
                {
                    installed = installed || p.isInstalled;
                    if (!p.displayName.empty())
                    {
                        depName = p.displayName;
                    }
                }
            }
            ImGui::SetCursorPosX(rowX + markWidth);
            if (installed)
            {
                ImGui::TextColored(Palette::Dim, Tr("Needs %s"), depName.c_str());
            }
            else
            {
                ImGui::TextColored(Palette::Amber, Tr("Needs %s, which is not installed"), depName.c_str());
            }
            if (ImGui::IsItemHovered())
            {
                DekiEditor::Tooltip(installed ? TrMark("%s is installed, so this feature builds.")
                                              : TrMark("Install %s to use this feature. Until then it builds as a "
                                                       "step that logs what is missing."),
                                    depName.c_str());
            }
        }
        ImGui::PopID();
    }
    Gap(8.0f);
    ui.Unindent(aligned);
    DekiEditor::SchematicSectionEnd();
    if (changed)
    {
        m_StripSettings.Save(project->GetPath());
        m_StripPlanValid = false;  // recomputed on the next draw, with the new pins
    }
}

void PackageManagerPanel::DrawAddRegistryPopup()
{
    auto& ui = EditorUI::Get();

    if (m_ShowAddRegistryPopup)
    {
        ui.OpenPopup(TrLabel("Add Registry"));
    }

    float vx = 0.0f, vy = 0.0f, vw = 0.0f, vh = 0.0f;
    ui.GetMainViewportRect(&vx, &vy, &vw, &vh);
    ui.SetNextWindowPos(vx + vw * 0.5f, vy + vh * 0.5f, 0.5f, 0.5f);
    ui.SetNextWindowSize(m_App->Dpi(440.0f), 0.0f, false);
    ui.PushStyleVar(EditorUI::StyleVar::WindowPadding, m_App->Dpi(18.0f), m_App->Dpi(16.0f));

    if (ui.BeginPopupModal(TrLabel("Add Registry"), &m_ShowAddRegistryPopup, EditorUI::WinNoSavedSettings))
    {
        ui.Text(Tr("Add a package registry."));
        ui.Spacing();
        Gap(8.0f);
        TextCol(ui, Palette::Dim, Tr("Registry URL (must serve index.json)"));
        Gap(3.0f);

        float aw = 0.0f;
        ui.GetContentRegionAvail(&aw, nullptr);
        ui.SetNextItemWidth(aw);
        ui.InputTextWithHint("##reg_url", "https://example.com/registry", m_AddRegistryUrl,
                             static_cast<int>(sizeof(m_AddRegistryUrl)));

        ui.Spacing();
        ui.Spacing();

        float btnAvailW = 0.0f;
        ui.GetContentRegionAvail(&btnAvailW, nullptr);
        const float gap = m_App->Dpi(8.0f);
        const float btnW = (btnAvailW - gap) * 0.5f;

        ui.PushButtonTextAlign(0.5f, 0.5f);
        if (ui.Button(TrLabel("Cancel"), btnW, 0.0f))
        {
            m_ShowAddRegistryPopup = false;
            ui.CloseCurrentPopup();
        }
        ui.SameLine(0.0f, gap);
        ui.PushStyleColor(EditorUI::Col::Button, Pack(Palette::AccentDim));
        ui.PushStyleColor(EditorUI::Col::ButtonHovered, Pack(Palette::Accent));
        ui.PushStyleColor(EditorUI::Col::ButtonActive, Pack(Palette::Accent));
        if (ui.Button(TrLabel("Add"), btnW, 0.0f))
        {
            std::string url = m_AddRegistryUrl;
            if (!url.empty())
            {
                // Display name: the URL without its scheme or trailing slashes.
                std::string name = url;
                if (name.find("https://") == 0)
                {
                    name = name.substr(8);
                }
                else if (name.find("http://") == 0)
                {
                    name = name.substr(7);
                }
                while (!name.empty() && name.back() == '/')
                {
                    name.pop_back();
                }

                bool exists = false;
                for (const auto& r : m_CustomRegistries)
                {
                    if (r.url == url)
                    {
                        exists = true;
                        break;
                    }
                }

                if (!exists)
                {
                    CustomRegistryInfo reg;
                    reg.name = name;
                    reg.url = url;
                    m_CustomRegistries.push_back(reg);

                    if (auto* project = m_App->GetProject())
                    {
                        SaveCustomRegistries(project->GetPath());
                    }

                    FetchCustomRegistry(reg, true);
                    m_StatusMessage = Format(Tr("Registry added: %s"), name);
                }
                else
                {
                    m_StatusMessage = Tr("Registry already exists");
                }
            }
            m_ShowAddRegistryPopup = false;
            ui.CloseCurrentPopup();
        }
        ui.PopStyleColor(3);
        ui.PopStyleVar();  // ButtonTextAlign

        ui.EndPopup();
    }
    ui.PopStyleVar();  // WindowPadding
}

void PackageManagerPanel::FetchCustomRegistry(const CustomRegistryInfo& registry, bool forceRefresh)
{
    m_RegistryFetching = true;
    std::string url = registry.url;
    std::string name = registry.name;

    std::thread(
        [this, url, name]()
        {
            // Only the download happens here; the package list is main thread only.
            std::string indexUrl = url + "/index.json";
            std::string json = DekiEditor::EditorHttpUtils::FetchUrl(indexUrl);

            m_PackageManager->PostToMainThread(
                [this, json, name]()
                {
                    if (!json.empty())
                    {
                        auto* registrySource = m_PackageManager->GetRegistrySource();
                        if (registrySource)
                        {
                            auto packages = registrySource->ParseIndexJson(json);
                            for (const auto& entry : packages)
                            {
                                // Deprecated: not offered from this registry either.
                                if (entry.deprecated)
                                {
                                    m_ReplacedBy[entry.id] = entry.replacedBy;
                                    continue;
                                }
                                PackageEntry pkg;
                                pkg.id = entry.id;
                                pkg.name = entry.id;
                                pkg.displayName = entry.displayName;
                                pkg.description = entry.description;
                                pkg.experimental = entry.experimental;
                                pkg.minEngine = entry.minEngine;
                                pkg.url = "https://github.com/" + entry.repo;
                                pkg.source = PackageSourceType::Custom;
                                pkg.packageType = PackageType::DekiPackage;
                                pkg.isInstalled = false;
                                pkg.availableVersions = { entry.latest };
                                pkg.requiredPackages = entry.requiredPackages;
                                pkg.registrySource = name;
                                m_PackageManager->AddPackageIfNew(pkg);
                            }
                        }
                    }
                    m_RegistryFetching = false;
                });
        })
        .detach();
}

void PackageManagerPanel::LoadCustomRegistries(const std::string& projectPath)
{
    namespace fs = std::filesystem;
    fs::path path = fs::path(projectPath) / "deki.json";
    if (!fs::exists(path))
    {
        return;
    }

    try
    {
        std::ifstream file(path);
        nlohmann::json j;
        file >> j;

        m_CustomRegistries.clear();
        if (j.contains("registries") && j["registries"].is_array())
        {
            for (const auto& entry : j["registries"])
            {
                CustomRegistryInfo reg;
                reg.url = entry.value("url", "");
                reg.name = entry.value("name", reg.url);
                if (!reg.url.empty())
                {
                    m_CustomRegistries.push_back(reg);
                }
            }
        }
    }
    catch (const std::exception& e)
    {
        DEKI_LOG_WARNING("PackageManagerPanel: package manifest unreadable (%s); its features and defines are omitted",
                         e.what());
    }
}

void PackageManagerPanel::SaveCustomRegistries(const std::string& projectPath)
{
    namespace fs = std::filesystem;
    fs::path path = fs::path(projectPath) / "deki.json";

    nlohmann::json j;
    // Keep the rest of deki.json
    if (fs::exists(path))
    {
        try
        {
            std::ifstream file(path);
            file >> j;
        }
        catch (const std::exception& e)
        {
            DEKI_LOG_WARNING(
                "PackageManagerPanel: package manifest unreadable (%s); its features and defines are omitted",
                e.what());
        }
    }

    nlohmann::json regs = nlohmann::json::array();
    for (const auto& reg : m_CustomRegistries)
    {
        regs.push_back({ { "name", reg.name }, { "url", reg.url } });
    }
    j["registries"] = regs;

    try
    {
        std::ofstream file(path);
        file << j.dump(2);
    }
    catch (const std::exception& e)
    {
        DEKI_LOG_WARNING("PackageManagerPanel: package manifest unreadable (%s); its features and defines are omitted",
                         e.what());
    }
}

}  // namespace DekiEditor
