#include "SceneToolbar.h"
#include "../../EditorApp.h"
#include "../../core/Project.h"
#include "PreviewLook.h"
#include <deki-editor/SceneView.h>
#include <deki-editor/EditorTheme.h>
#include <deki-editor/Localization.h>
#include <deki-editor/Motion.h>
#include <deki-editor/IconsTabler.h>
#include "imgui.h"
#include <algorithm>
#include <functional>

namespace DekiEditor
{

SceneToolbar::SceneToolbar(EditorApp* app)
    : m_App(app)
{
}

void SceneToolbar::CycleTool()
{
    switch (m_CurrentTool)
    {
        case SceneTool::Select: m_CurrentTool = SceneTool::Move; break;
        case SceneTool::Move: m_CurrentTool = SceneTool::Rect; break;
        case SceneTool::Rect: m_CurrentTool = m_View3D ? SceneTool::Rotate : SceneTool::Select; break;
        case SceneTool::Rotate: m_CurrentTool = SceneTool::Select; break;
    }
}

void SceneToolbar::Draw(float& zoom, float& panOffsetX, float& panOffsetY, bool& needsCentering)
{
    // A strip like ConsolePanel's toolbar: flat fixed-height cells between 1px
    // dividers. An enabled cell shows its icon in the accent colour on a faint
    // fill, hover a fainter fill, and a 1px line closes the bottom edge.
    const float dpi = m_App->Dpi(1.0f);
    const float rowH = 34.0f * dpi;
    const ImVec2 rowMin = ImGui::GetCursorScreenPos();
    const float avail = ImGui::GetContentRegionAvail().x;
    const ImVec2 rowMax(rowMin.x + avail, rowMin.y + rowH);
    m_RowMin = rowMin;
    m_RowMax = rowMax;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 colLine = ImGui::ColorConvertFloat4ToU32(Palette::Line2);
    const ImU32 colDim = ImGui::ColorConvertFloat4ToU32(Palette::Dim);
    const ImU32 colAccent = ImGui::ColorConvertFloat4ToU32(Palette::Accent);
    const ImU32 colActiveBg = IM_COL32(255, 255, 255, 10);
    const ImU32 colHoverBg = IM_COL32(255, 255, 255, 6);

    float cursorX = rowMin.x;

    auto drawDivider = [&](float x) { dl->AddLine(ImVec2(x, rowMin.y), ImVec2(x, rowMax.y), colLine, 1.0f); };

    auto iconBtn =
        [&](const char* id, const char* icon, const char* tooltip, bool active, const std::function<void()>& onClick)
    {
        const ImVec2 iconSz = ImGui::CalcTextSize(icon);
        const float w = iconSz.x + 22.0f * dpi;
        ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
        ImGui::PushID(id);
        bool clicked = ImGui::InvisibleButton(id, ImVec2(w, rowH));
        bool hovered = ImGui::IsItemHovered();
        if (hovered && tooltip)
        {
            DekiEditor::Tooltip("%s", Tr(tooltip));
        }
        // Active and hover backgrounds fade in and out; hover shows only
        // while the cell is not active.
        const float hoverT = DekiEditor::Motion::ItemHover(hovered);
        const float pressT = DekiEditor::Motion::ItemPress();
        const float activeT = DekiEditor::Motion::EaseOut(
            DekiEditor::Motion::To(ImGui::GetItemID() ^ 0xAC71u, active ? 1.0f : 0.0f, DekiEditor::Motion::kFast));
        ImGui::PopID();
        if (activeT > 0.0f)
        {
            dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                              DekiEditor::Motion::WithAlpha(colActiveBg, activeT));
        }
        if (hoverT * (1.0f - activeT) > 0.0f)
        {
            dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                              DekiEditor::Motion::WithAlpha(colHoverBg, hoverT * (1.0f - activeT)));
        }
        if (pressT > 0.0f)
        {
            dl->AddRectFilled(ImVec2(cursorX, rowMin.y), ImVec2(cursorX + w, rowMax.y),
                              DekiEditor::Motion::PressShade(pressT));
        }
        const ImU32 fg = active ? colAccent : colDim;
        dl->AddText(ImVec2(cursorX + (w - iconSz.x) * 0.5f, rowMin.y + (rowH - iconSz.y) * 0.5f), fg, icon);
        cursorX += w;
        drawDivider(cursorX);
        if (clicked && onClick)
        {
            onClick();
        }
    };

    drawDivider(cursorX);

    // Tools.
    iconBtn("select", ICON_TI_POINTER, TrMark("Select (Q)"), m_CurrentTool == SceneTool::Select,
            [&] { m_CurrentTool = SceneTool::Select; });
    iconBtn("move", ICON_TI_ARROWS_MOVE, TrMark("Move (W)"), m_CurrentTool == SceneTool::Move,
            [&] { m_CurrentTool = SceneTool::Move; });
    iconBtn("rect", ICON_TI_FRAME, TrMark("Rect (R)"), m_CurrentTool == SceneTool::Rect,
            [&] { m_CurrentTool = SceneTool::Rect; });
    const bool depth = m_App->ProjectDeclaresDepth();
    m_View3D = m_View3D && depth;
    if (m_View3D)
    {
        iconBtn("rotate", ICON_TI_ROTATE_CLOCKWISE_2, TrMark("Rotate (E)"), m_CurrentTool == SceneTool::Rotate,
                [&] { m_CurrentTool = SceneTool::Rotate; });
    }

    // Anchor edge toggle, only with the Rect tool.
    if (m_CurrentTool == SceneTool::Rect)
    {
        iconBtn("anchor", ICON_TI_ANCHOR,
                m_RectAnchorEdge ? TrMark("Anchor opposite edge (click to resize from center)")
                                 : TrMark("Resize from center (click to anchor opposite edge)"),
                m_RectAnchorEdge, [&] { m_RectAnchorEdge = !m_RectAnchorEdge; });
    }

    // The 3D view, for a project with depth.
    if (depth)
    {
        iconBtn("view3d", ICON_TI_BOX,
                m_View3D ? TrMark("3D view: Alt+drag orbits, right-drag looks (WASD flies, the wheel sets how "
                                  "fast), middle-drag pans, F frames the selection. Click for the 2D view")
                         : TrMark("Switch to the 3D view, to orbit round the scene"),
                m_View3D, [&] { m_View3D = !m_View3D; });
    }

    iconBtn("grid", ICON_TI_GRID_DOTS, TrMark("Toggle Grid"), m_ShowGrid, [&] { m_ShowGrid = !m_ShowGrid; });

    // Grid size: a borderless numeric cell the row's height, like the
    // console's search input.
    {
        const float cellW = 64.0f * dpi;
        const float framePadY = std::max(0.0f, (rowH - ImGui::GetFontSize()) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * dpi, framePadY));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, colHoverBg);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, colActiveBg);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Dim);
        ImGui::SetNextItemWidth(cellW);
        ImGui::DragInt("##GridSize", &m_GridSize, 1, 8, 64, "%d px");
        if (ImGui::IsItemHovered())
        {
            DekiEditor::Tooltip("Grid size. Drag to change, or double-click to type.");
        }
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(2);
        cursorX += cellW;
        drawDivider(cursorX);
    }

    iconBtn("outlines", ICON_TI_SCAN, TrMark("Toggle Outlines"), m_ShowOutlines,
            [&] { m_ShowOutlines = !m_ShowOutlines; });

    // Gizmos: device frame, camera rect, selection bounds.
    iconBtn("gizmos", ICON_TI_VECTOR, TrMark("Toggle Gizmos"), m_ShowGizmos, [&] { m_ShowGizmos = !m_ShowGizmos; });

    // Zoom reset to 1:1, an action that is never shown active.
    iconBtn("fitview", ICON_TI_MAXIMIZE, TrMark("Reset zoom 1:1"), false,
            [&]
            {
                zoom = 1.0f;
                needsCentering = true;
            });

    // The previewed screen's format, or an e-ink panel's look: the same choice
    // as the Play view's picker, for both views. Play renders in it, so it is
    // locked while playing.
    {
        SceneView& view = SceneView::Get();
        Deki::ColorFormat format = view.GetPreviewFormat();
        SceneView::PreviewLook look = view.GetPreviewLook();
        const char* label = PreviewFormatLabel(format, look);
        const float width = SchematicToolbarComboWidth(label);
        ImGui::SetCursorScreenPos(ImVec2(cursorX, rowMin.y));
        ImGui::SetNextItemWidth(width);
        ImGui::BeginDisabled(!m_App->IsStopped());
        const bool open = SchematicBeginToolbarCombo("##sceneformat", label, rowH);
        if (!open && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            DekiEditor::Tooltip("%s", Tr("Pixel format of the previewed screen, for the Scene and Play views"));
        }
        if (open)
        {
            if (PreviewFormatItems(format, look))
            {
                view.SetPreviewFormat(format);
                view.SetPreviewLook(look);
            }
            SchematicEndToolbarCombo();
        }
        ImGui::EndDisabled();
        cursorX += width;
        drawDivider(cursorX);
    }

    m_CellsRightX = cursorX;

    // Take the row's space in the layout and draw the bottom line.
    ImGui::SetCursorScreenPos(ImVec2(rowMin.x, rowMax.y));
    dl->AddLine(ImVec2(rowMin.x, rowMax.y), ImVec2(rowMax.x, rowMax.y), colLine, 1.0f);
}

}  // namespace DekiEditor
