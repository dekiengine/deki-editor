#include "ProjectManagerScreen.h"

#include "EditorApp.h"
#include "EditorVersion.h"
#include "services/EditorUpdater.h"
#include "services/UpdateCheck.h"
#include "services/FileDialogs.h"
#include <deki-editor/ProcessLaunch.h>
#include <deki-editor/BundledToolchain.h>
#include <deki-editor/EditorPaths.h>
#include <deki/LogSystem.h>
#include "services/ProjectRegistry.h"
#include "widgets/LanguagePicker.h"

#include <deki-editor/EditorTheme.h>
#include <deki-editor/IconsTabler.h>
#include <deki-editor/Localization.h>

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace DekiEditor
{

namespace
{

// The last-opened stamp in plain words. Coarse past a day: the list is sorted
// by recency, so the exact hour of last month's project adds nothing.
std::string RelativeTime(int64_t stamp)
{
    if (stamp <= 0)
    {
        return Tr("never opened");
    }

    using namespace std::chrono;
    const int64_t now = duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
    const int64_t delta = now - stamp;

    char buf[64];
    if (delta < 60)
    {
        return Tr("just now");
    }
    if (delta < 3600)
    {
        std::snprintf(buf, sizeof(buf), Tr("%lld min ago"), static_cast<long long>(delta / 60));
        return buf;
    }
    if (delta < 86400)
    {
        std::snprintf(buf, sizeof(buf), Tr("%lld hours ago"), static_cast<long long>(delta / 3600));
        return buf;
    }
    if (delta < 172800)
    {
        return Tr("yesterday");
    }
    if (delta < 2592000)
    {
        std::snprintf(buf, sizeof(buf), Tr("%lld days ago"), static_cast<long long>(delta / 86400));
        return buf;
    }
    if (delta < 31536000)
    {
        std::snprintf(buf, sizeof(buf), Tr("%lld months ago"), static_cast<long long>(delta / 2592000));
        return buf;
    }
    return Tr("over a year ago");
}

bool ContainsNoCase(const std::string& haystack, const std::string& needle)
{
    if (needle.empty())
    {
        return true;
    }
    auto it = std::search(
        haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b)
        { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    return it != haystack.end();
}

// Draws text in one of the theme fonts at a CSS-px size. PushFont applies
// FontScaleDpi, and GetFontSize() reads back the physical size AddText wants,
// as the menu bar's window controls do.
void TextAt(ImDrawList* dl, ImFont* font, float cssPx, ImVec2 pos, ImU32 col, const char* text)
{
    ImGui::PushFont(font ? font : ImGui::GetFont(), cssPx);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, col, text);
    ImGui::PopFont();
}

ImVec2 MeasureIn(ImFont* font, float cssPx, const char* text)
{
    ImGui::PushFont(font ? font : ImGui::GetFont(), cssPx);
    const ImVec2 size = ImGui::CalcTextSize(text);
    ImGui::PopFont();
    return size;
}

// Secondary text on this screen: paths, times, labels. Palette::Dim is meant
// for chrome in dense panels and is too faint for text a person reads here.
constexpr ImVec4 kSecondary = ImVec4(0.72f, 0.71f, 0.69f, 1.0f);  // #b8b5b0

// A small filled label: the platform id, the engine version, or the MISSING
// marker. Right-aligned to rightEdge; returns the width it took.
float DrawChip(ImDrawList* dl, ImVec2 rightEdge, ImU32 fg, ImU32 border, const char* text, float s)
{
    const ImVec2 textSize = MeasureIn(g_FontUISmall, 12.0f, text);
    const float padX = 8.0f * s;
    const float padY = 4.0f * s;

    const ImVec2 max(rightEdge.x, rightEdge.y + textSize.y + padY * 2.0f);
    const ImVec2 min(max.x - (textSize.x + padX * 2.0f), rightEdge.y);

    dl->AddRectFilled(min, max, ImGui::GetColorU32(Palette::Line), 4.0f * s);
    dl->AddRect(min, max, border, 4.0f * s);
    TextAt(dl, g_FontUISmall, 12.0f, ImVec2(min.x + padX, min.y + padY), fg, text);
    return max.x - min.x;
}

}  // namespace

void ProjectManagerScreen::OnShown()
{
    ProjectRegistry::Get().Refresh();
    m_Error.clear();
    m_PendingOpen.clear();

    BuildPlace place;
    place.editorDir = EditorPaths::GetExecutableDir();
    place.toolsReadAnyPath = ToolsReadAnyPath(ResolveTool("ld"));
    m_PlaceWarnings = CheckEditorPlace(place);
    for (const BuildHelp& help : m_PlaceWarnings)
    {
        DEKI_LOG_WARNING("Projects may not build from here. %s", help.Line().c_str());
    }

    // Select the most recent project, so Enter alone reopens what the user
    // was last in: the common case on every launch.
    m_Selected = ProjectRegistry::Get().Entries().empty() ? -1 : 0;
}

std::string ProjectManagerScreen::ConsumePendingOpen()
{
    std::string path;
    path.swap(m_PendingOpen);
    return path;
}

void ProjectManagerScreen::RebuildFilter()
{
    m_Filtered.clear();
    const std::string needle = m_Search;
    const auto& entries = ProjectRegistry::Get().Entries();
    for (int i = 0; i < static_cast<int>(entries.size()); ++i)
    {
        if (ContainsNoCase(entries[i].name, needle) || ContainsNoCase(entries[i].path, needle))
        {
            m_Filtered.push_back(i);
        }
    }

    // Keep the selection on a visible row, so Open and Remove never act on a
    // row the search hides.
    if (std::find(m_Filtered.begin(), m_Filtered.end(), m_Selected) == m_Filtered.end())
    {
        m_Selected = m_Filtered.empty() ? -1 : m_Filtered.front();
    }
}

void ProjectManagerScreen::ImportProject()
{
    // The result arrives on a later frame, so it only sets member state that
    // the next draw reads.
    FileDialogs::OpenFolder(TrMark("Select a Deki project folder"),
                            [this](const std::string& path)
                            {
                                if (path.empty())
                                {
                                    return;
                                }

                                if (!ProjectRegistry::IsProjectDir(path))
                                {
                                    char error[512];
                                    std::snprintf(error, sizeof(error),
                                                  Tr("%s is not a Deki project - there is no deki.json in "
                                                     "that folder."),
                                                  fs::path(path).filename().string().c_str());
                                    m_Error = error;
                                    return;
                                }

                                m_Error.clear();
                                ProjectRegistry::Get().Add(path);
                                m_PendingOpen = path;
                            });
}

void ProjectManagerScreen::Draw()
{
    const float s = ImGui::GetStyle().FontScaleDpi;

    RebuildFilter();

    const float pad = 40.0f * s;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 start = ImGui::GetCursorPos();

    // One centred column with a capped width: on a large monitor a full-width
    // list puts the name and the date far apart with nothing between.
    const float contentW = std::min(avail.x - pad * 2.0f, 960.0f * s);

    // The body is as tall as the projects need, not the window. It is sized
    // from the whole list, not the filtered one, so typing a search does not
    // make the column jump.
    const float headerH = 81.0f * s;
    const float rowStride = 82.0f * s;  // card height + gap, see DrawProjectList
    const float railMinH = 290.0f * s;
    const size_t entryCount = ProjectRegistry::Get().Entries().size();
    const float availBodyH = avail.y - headerH - pad * 1.4f;
    float bodyH = entryCount == 0 ? 260.0f * s
                                  : std::max(railMinH, static_cast<float>(entryCount) * rowStride + 8.0f * s +
                                                           (m_Error.empty() ? 0.0f : 26.0f * s));
    bodyH = std::max(std::min(bodyH, availBodyH), 120.0f * s);

    if (!UpdateCheck::AvailableVersion().empty() && EditorUpdater::CanUpdateInPlace())
    {
        ImGui::SetCursorPos(ImVec2(start.x + pad, start.y + pad * 0.4f));
        DrawUpdateBanner();
    }

    // Sit slightly above the middle, where the eye lands first.
    const float warningsH = DrawPlaceWarnings(contentW, false);
    bodyH = std::max(std::min(bodyH, availBodyH - warningsH), 120.0f * s);
    const float blockH = warningsH + headerH + bodyH;
    const float top = std::max(pad * 0.7f, (avail.y - blockH) * 0.42f);
    ImGui::SetCursorPos(ImVec2(start.x + std::max(pad, (avail.x - contentW) * 0.5f), start.y + top));

    ImGui::BeginGroup();

    DrawPlaceWarnings(contentW, true);

    // --- Header: title on the left, search on the right ---
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();

        TextAt(dl, g_FontDisplay, 28.0f, origin, ImGui::GetColorU32(Palette::Fg), Tr("Projects"));

        const size_t total = ProjectRegistry::Get().Entries().size();
        char subtitle[96];
        std::snprintf(subtitle, sizeof(subtitle),
                      total == 1 ? Tr("%zu project on this machine") : Tr("%zu projects on this machine"), total);
        TextAt(dl, g_FontUISmall, 13.0f, ImVec2(origin.x, origin.y + 36.0f * s), ImGui::GetColorU32(kSecondary),
               subtitle);

        // Search field, right-aligned with the list below.
        const float searchW = 240.0f * s;
        ImGui::SetCursorScreenPos(ImVec2(origin.x + contentW - searchW, origin.y + 6.0f * s));
        ImGui::SetNextItemWidth(searchW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * s, 7.0f * s));
        // Not focused on arrival: while the search box is active, ImGui takes
        // the arrow keys and Enter that drive the list below.
        ImGui::InputTextWithHint("##ProjectSearch", Tr(ICON_TI_SEARCH "  Search projects"), m_Search, sizeof(m_Search));
        ImGui::PopStyleVar();

        // The language, left of the search and as tall: set before opening a
        // project.
        const float languageW = 130.0f * s;
        ImGui::SetCursorScreenPos(ImVec2(origin.x + contentW - searchW - 10.0f * s - languageW, origin.y + 6.0f * s));
        ImGui::SetNextItemWidth(languageW);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * s, 7.0f * s));
        DrawLanguagePicker("##language");
        ImGui::PopStyleVar();

        ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + 62.0f * s));

        // Hairline under the header, matching the menu bar's separator weight.
        const float lineY = std::floor(ImGui::GetCursorScreenPos().y);
        dl->AddRectFilled(ImVec2(origin.x, lineY), ImVec2(origin.x + contentW, lineY + 1.0f),
                          ImGui::GetColorU32(Palette::Line2));
    }

    ImGui::Dummy(ImVec2(0.0f, 18.0f * s));

    // --- Body: the project list beside the action rail ---
    const float railW = 200.0f * s;
    const float gap = 20.0f * s;
    const float listW = contentW - railW - gap;

    if (entryCount == 0)
    {
        DrawEmptyState(contentW, bodyH);
    }
    else
    {
        DrawProjectList(listW, bodyH);
        ImGui::SameLine(0.0f, gap);
        DrawActionRail(railW, bodyH);
    }

    ImGui::EndGroup();

    // --- Keyboard: arrows move the selection, Enter opens it ---
    if (!ImGui::IsAnyItemActive() && !m_Filtered.empty())
    {
        auto pos = std::find(m_Filtered.begin(), m_Filtered.end(), m_Selected);
        const int cursor = (pos == m_Filtered.end()) ? 0 : static_cast<int>(pos - m_Filtered.begin());

        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
        {
            m_Selected = m_Filtered[std::min(cursor + 1, static_cast<int>(m_Filtered.size()) - 1)];
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
        {
            m_Selected = m_Filtered[std::max(cursor - 1, 0)];
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
        {
            const auto& entries = ProjectRegistry::Get().Entries();
            if (m_Selected >= 0 && m_Selected < static_cast<int>(entries.size()) && !entries[m_Selected].missing)
            {
                m_PendingOpen = entries[m_Selected].path;
            }
        }
    }
}

// The warnings about the editor's own folder, one amber-edged card each:
// what is wrong, then what to do. Returns the height they take; with `draw`
// false only measures, so the column can be centred around them.
float ProjectManagerScreen::DrawPlaceWarnings(float width, bool draw)
{
    if (m_PlaceWarnings.empty())
    {
        return 0.0f;
    }
    const float s = ImGui::GetStyle().FontScaleDpi;
    const float padX = 16.0f * s;
    const float padY = 12.0f * s;
    const float gap = 10.0f * s;
    const float lineGap = 4.0f * s;
    const float wrap = width - padX * 2.0f;
    float total = 0.0f;
    for (const BuildHelp& help : m_PlaceWarnings)
    {
        const std::string& what = help.whatShown.empty() ? help.what : help.whatShown;
        const std::string& todo = help.todoShown.empty() ? help.todo : help.todoShown;
        const float whatH = ImGui::CalcTextSize(what.c_str(), nullptr, false, wrap).y;
        const float todoH = ImGui::CalcTextSize(todo.c_str(), nullptr, false, wrap).y;
        const float cardH = padY * 2.0f + whatH + lineGap + todoH;
        if (draw)
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            dl->AddRectFilled(at, ImVec2(at.x + width, at.y + cardH), ImGui::GetColorU32(Palette::Panel));
            dl->AddRect(at, ImVec2(at.x + width, at.y + cardH), ImGui::GetColorU32(Palette::Line2));
            dl->AddRectFilled(at, ImVec2(at.x + 3.0f * s, at.y + cardH), ImGui::GetColorU32(Palette::Amber));
            dl->AddText(nullptr, 0.0f, ImVec2(at.x + padX, at.y + padY), ImGui::GetColorU32(Palette::Amber),
                        what.c_str(), nullptr, wrap);
            dl->AddText(nullptr, 0.0f, ImVec2(at.x + padX, at.y + padY + whatH + lineGap),
                        ImGui::GetColorU32(Palette::Fg), todo.c_str(), nullptr, wrap);
            ImGui::Dummy(ImVec2(width, cardH + gap));
        }
        total += cardH + gap;
    }
    if (draw)
    {
        ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
    }
    return total + 8.0f * s + ImGui::GetStyle().ItemSpacing.y * static_cast<float>(m_PlaceWarnings.size() + 1);
}

void ProjectManagerScreen::DrawUpdateBanner()
{
    const std::string version = UpdateCheck::AvailableVersion();
    switch (EditorUpdater::GetState())
    {
        case EditorUpdater::State::Idle:
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s %s", Tr("A new version of Deki is available:"), version.c_str());
            ImGui::SameLine();
            if (ImGui::Button(Tr("Update")))
            {
                EditorUpdater::Start(version);
            }
            break;
        case EditorUpdater::State::Working:
            ImGui::TextUnformatted(EditorUpdater::GetStatus().c_str());
            break;
        case EditorUpdater::State::Ready:
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(EditorUpdater::GetStatus().c_str());
            ImGui::SameLine();
            if (ImGui::Button(Tr("Restart")) && EditorUpdater::ApplyAndRestart())
            {
                m_App->RequestQuit();
            }
            break;
        case EditorUpdater::State::Failed:
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(EditorUpdater::GetStatus().c_str());
            ImGui::SameLine();
            if (ImGui::Button(Tr("Try Again")))
            {
                EditorUpdater::Start(version);
            }
            break;
    }
}

void ProjectManagerScreen::DrawProjectList(float width, float height)
{
    const float s = ImGui::GetStyle().FontScaleDpi;
    const auto& entries = ProjectRegistry::Get().Entries();

    // Room for the error line, when there is one.
    const float errorH = m_Error.empty() ? 0.0f : 26.0f * s;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::Bg);
    ImGui::BeginChild("##ProjectList", ImVec2(width, height - errorH), ImGuiChildFlags_None);

    if (m_Filtered.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kSecondary);
        ImGui::SetCursorPos(ImVec2(4.0f * s, 12.0f * s));
        ImGui::TextUnformatted(Tr("No project matches that search."));
        ImGui::PopStyleColor();
    }

    const float rowH = 72.0f * s;
    const float rounding = 6.0f * s;

    // Each project is a card with its own fill and outline, so rows read as
    // separate items. The Selectable only provides the hit box; the card
    // draws every state itself.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 10.0f * s));
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0, 0, 0, 0));

    for (int idx : m_Filtered)
    {
        const ProjectEntry& entry = entries[idx];
        ImGui::PushID(idx);

        const ImVec2 rowMin = ImGui::GetCursorScreenPos();
        const float rowW = ImGui::GetContentRegionAvail().x;
        const bool selected = (m_Selected == idx);

        if (ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(rowW, rowH)))
        {
            m_Selected = idx;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !entry.missing)
            {
                m_PendingOpen = entry.path;
            }
        }

        if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
        {
            m_Selected = idx;
        }

        PushContextMenuPopupStyle();
        const bool rowMenu = ImGui::BeginPopupContextItem("##rowMenu");
        ImGui::PopStyleVar();  // WindowPadding, baked by the Begin
        if (rowMenu)
        {
            PushContextMenuItemStyle();
            if (ImGui::MenuItem(TrLabel("Open"), nullptr, false, !entry.missing))
            {
                m_PendingOpen = entry.path;
            }
            if (ImGui::MenuItem(TrLabel("Show in File Explorer"), nullptr, false, !entry.missing))
            {
                RevealInFileManager(entry.path);
            }
            ImGui::Separator();
            if (ImGui::MenuItem(TrLabel("Remove from List")))
            {
                // Removing invalidates idx and the entries reference, so the
                // row loop ends here.
                ProjectRegistry::Get().Remove(entry.path);
                m_Selected = -1;
                ImGui::PopStyleVar();  // ItemSpacing
                ImGui::EndPopup();
                ImGui::PopID();
                break;
            }
            ImGui::PopStyleVar();  // ItemSpacing
            ImGui::EndPopup();
        }

        const bool hovered = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 rowMax(rowMin.x + rowW, rowMin.y + rowH);

        // Card: fill, then an outline that brightens on hover and turns accent
        // when selected.
        {
            const ImVec4 border = selected ? Palette::Accent : (hovered ? Palette::Line3 : Palette::Line2);

            dl->AddRectFilled(rowMin, rowMax, ImGui::GetColorU32(hovered ? Palette::Line : Palette::Bg2), rounding);
            if (selected)
            {
                dl->AddRectFilled(
                    rowMin, rowMax,
                    ImGui::GetColorU32(ImVec4(Palette::Accent.x, Palette::Accent.y, Palette::Accent.z, 0.08f)),
                    rounding);
            }
            dl->AddRect(ImVec2(rowMin.x + 0.5f, rowMin.y + 0.5f), ImVec2(rowMax.x - 0.5f, rowMax.y - 0.5f),
                        ImGui::GetColorU32(border), rounding, 0, selected ? 1.5f * s : 1.0f);
        }

        // Icon tile.
        {
            const float tile = 40.0f * s;
            const ImVec2 tileMin(rowMin.x + 16.0f * s, rowMin.y + (rowH - tile) * 0.5f);
            const ImVec2 tileMax(tileMin.x + tile, tileMin.y + tile);
            dl->AddRectFilled(tileMin, tileMax, ImGui::GetColorU32(Palette::Bg), 6.0f * s);
            dl->AddRect(tileMin, tileMax, ImGui::GetColorU32(Palette::Line2), 6.0f * s);

            const char* icon = entry.missing ? ICON_TI_ALERT_TRIANGLE : ICON_TI_FOLDER;
            const ImVec4 iconCol = entry.missing ? Palette::Red : Palette::FolderIcon;
            const ImVec2 iconSize = MeasureIn(nullptr, 20.0f, icon);
            TextAt(dl, nullptr, 20.0f,
                   ImVec2(tileMin.x + (tile - iconSize.x) * 0.5f, tileMin.y + (tile - iconSize.y) * 0.5f),
                   ImGui::GetColorU32(iconCol), icon);
        }

        const float textX = rowMin.x + 72.0f * s;

        // Right column first: the name and path clip against what it leaves.
        float rightEdge = rowMax.x - 34.0f * s;  // room for the hover chevron
        {
            const std::string when = RelativeTime(entry.lastOpened);
            const ImVec2 whenSize = MeasureIn(g_FontUISmall, 13.0f, when.c_str());
            TextAt(dl, g_FontUISmall, 13.0f, ImVec2(rightEdge - whenSize.x, rowMin.y + 13.0f * s),
                   ImGui::GetColorU32(kSecondary), when.c_str());

            const float chipY = rowMin.y + 37.0f * s;
            float chipsW = 0.0f;
            if (entry.missing)
            {
                chipsW = DrawChip(dl, ImVec2(rightEdge, chipY), ImGui::GetColorU32(Palette::Red),
                                  ImGui::GetColorU32(Palette::Red), Tr("MISSING"), s);
            }
            else
            {
                if (!entry.platformId.empty())
                {
                    chipsW = DrawChip(dl, ImVec2(rightEdge, chipY), ImGui::GetColorU32(kSecondary),
                                      ImGui::GetColorU32(Palette::Line3), entry.platformId.c_str(), s) +
                             6.0f * s;
                }

                // The engine the project was last saved with. Amber when it is
                // not the engine this editor carries.
                if (!entry.engineVersion.empty())
                {
                    const bool matches = entry.engineVersion == EngineVersionString();
                    const ImVec4 col = matches ? kSecondary : Palette::Amber;
                    const std::string label = "Deki " + entry.engineVersion;
                    chipsW += DrawChip(dl, ImVec2(rightEdge - chipsW, chipY), ImGui::GetColorU32(col),
                                       ImGui::GetColorU32(matches ? Palette::Line3 : Palette::Amber), label.c_str(), s);
                }
            }

            rightEdge -= std::max({ whenSize.x, chipsW, 90.0f * s }) + 16.0f * s;
        }

        // Name and path, clipped so a long path stops before the right column.
        dl->PushClipRect(ImVec2(textX, rowMin.y), ImVec2(rightEdge, rowMax.y), true);
        const ImVec4 nameCol = entry.missing ? Palette::Dim : Palette::Fg;
        TextAt(dl, g_FontUIMed, 16.0f, ImVec2(textX, rowMin.y + 14.0f * s), ImGui::GetColorU32(nameCol),
               entry.name.c_str());
        TextAt(dl, g_FontMonoSmall, 12.5f, ImVec2(textX, rowMin.y + 41.0f * s), ImGui::GetColorU32(kSecondary),
               entry.path.c_str());
        dl->PopClipRect();

        // On hover, a chevron on the right shows the row can be opened.
        if (hovered && !entry.missing)
        {
            const ImVec2 chevSize = MeasureIn(nullptr, 14.0f, ICON_TI_CHEVRON_RIGHT);
            TextAt(dl, nullptr, 14.0f, ImVec2(rowMax.x - 14.0f * s - chevSize.x, rowMin.y + (rowH - chevSize.y) * 0.5f),
                   ImGui::GetColorU32(Palette::Dim), ICON_TI_CHEVRON_RIGHT);
        }

        ImGui::PopID();
    }

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();

    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (!m_Error.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Red);
        ImGui::PushFont(g_FontUISmall, 13.0f);
        ImGui::TextWrapped("%s", m_Error.c_str());
        ImGui::PopFont();
        ImGui::PopStyleColor();
    }
}

void ProjectManagerScreen::DrawActionRail(float width, float height)
{
    const float s = ImGui::GetStyle().FontScaleDpi;
    const auto& entries = ProjectRegistry::Get().Entries();
    const bool hasSelection = (m_Selected >= 0 && m_Selected < static_cast<int>(entries.size()));
    const bool canOpen = hasSelection && !entries[m_Selected].missing;

    ImGui::BeginChild("##ProjectActions", ImVec2(width, height), ImGuiChildFlags_None);

    const ImVec2 buttonSize(-FLT_MIN, 34.0f * s);

    // The primary action, filled in the accent colour: a first-time user must
    // find it.
    ImGui::PushStyleColor(ImGuiCol_Button, Palette::Accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.36f, 0.82f, 1.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.66f, 0.90f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Bg);
    if (ImGui::Button(TrLabel(ICON_TI_PLUS "  New Project"), buttonSize))
    {
        m_App->ShowNewProjectDialog();
    }
    ImGui::PopStyleColor(4);

    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));

    if (ImGui::Button(TrLabel(ICON_TI_FOLDER_PLUS "  Import..."), buttonSize))
    {
        ImportProject();
    }

    ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 16.0f * s));

    ImGui::BeginDisabled(!canOpen);
    if (ImGui::Button(TrLabel("Open"), buttonSize))
    {
        m_PendingOpen = entries[m_Selected].path;
    }
    ImGui::EndDisabled();

    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));

    ImGui::BeginDisabled(!canOpen);
    if (ImGui::Button(TrLabel(ICON_TI_EXTERNAL_LINK "  Show in Explorer"), buttonSize))
    {
        RevealInFileManager(entries[m_Selected].path);
    }
    ImGui::EndDisabled();

    ImGui::Dummy(ImVec2(0.0f, 6.0f * s));

    ImGui::BeginDisabled(!hasSelection);
    if (ImGui::Button(TrLabel(ICON_TI_TRASH "  Remove from List"), buttonSize))
    {
        ProjectRegistry::Get().Remove(entries[m_Selected].path);
        m_Selected = -1;
    }
    ImGui::EndDisabled();

    // Removing only forgets the entry. Say so, since the button shows a trash
    // can.
    ImGui::Dummy(ImVec2(0.0f, 8.0f * s));
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
    ImGui::PushFont(g_FontUISmall, 12.0f);
    ImGui::TextWrapped("%s", Tr("Removing a project only takes it off this list. Nothing is deleted from disk."));
    ImGui::PopFont();
    ImGui::PopStyleColor();

    // A project that does not open leaves the user here, with no Help menu:
    // the report is reachable from this screen too, for the selected project.
    ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 16.0f * s));
    if (ImGui::Button(TrLabel("Save a Problem Report..."), buttonSize))
    {
        m_App->SaveProblemReportNow(hasSelection ? entries[m_Selected].path : std::string());
    }

    ImGui::EndChild();
}

void ProjectManagerScreen::DrawEmptyState(float width, float height)
{
    const float s = ImGui::GetStyle().FontScaleDpi;

    ImGui::BeginChild("##ProjectEmpty", ImVec2(width, height), ImGuiChildFlags_None);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float blockW = 340.0f * s;
    ImGui::SetCursorPos(ImVec2((avail.x - blockW) * 0.5f, 40.0f * s));
    ImGui::BeginGroup();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    const ImVec2 iconSize = MeasureIn(nullptr, 34.0f, ICON_TI_DEVICE_GAMEPAD);
    TextAt(dl, nullptr, 34.0f, ImVec2(origin.x + (blockW - iconSize.x) * 0.5f, origin.y),
           ImGui::GetColorU32(Palette::Line3), ICON_TI_DEVICE_GAMEPAD);

    const char* title = Tr("No projects yet");
    const ImVec2 titleSize = MeasureIn(g_FontDisplay, 20.0f, title);
    TextAt(dl, g_FontDisplay, 20.0f, ImVec2(origin.x + (blockW - titleSize.x) * 0.5f, origin.y + 52.0f * s),
           ImGui::GetColorU32(Palette::Fg), title);

    const char* hint = Tr("Create one, or import a folder that already has a deki.json.");
    const ImVec2 hintSize = MeasureIn(g_FontUISmall, 13.0f, hint);
    TextAt(dl, g_FontUISmall, 13.0f, ImVec2(origin.x + (blockW - hintSize.x) * 0.5f, origin.y + 84.0f * s),
           ImGui::GetColorU32(kSecondary), hint);

    ImGui::Dummy(ImVec2(blockW, 116.0f * s));

    const float buttonW = 155.0f * s;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (blockW - buttonW * 2.0f - 10.0f * s) * 0.5f);

    ImGui::PushStyleColor(ImGuiCol_Button, Palette::Accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.36f, 0.82f, 1.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.66f, 0.90f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Bg);
    if (ImGui::Button(TrLabel(ICON_TI_PLUS "  New Project"), ImVec2(buttonW, 34.0f * s)))
    {
        m_App->ShowNewProjectDialog();
    }
    ImGui::PopStyleColor(4);

    ImGui::SameLine(0.0f, 10.0f * s);
    if (ImGui::Button(TrLabel(ICON_TI_FOLDER_PLUS "  Import..."), ImVec2(buttonW, 34.0f * s)))
    {
        ImportProject();
    }

    if (!m_Error.empty())
    {
        ImGui::Dummy(ImVec2(0.0f, 10.0f * s));
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Red);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + blockW);
        ImGui::TextWrapped("%s", m_Error.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    ImGui::EndGroup();
    ImGui::EndChild();
}

}  // namespace DekiEditor
