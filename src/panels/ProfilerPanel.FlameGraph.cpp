#include "ProfilerPanel.h"
#include "services/ProfilingService.h"
#include "imgui.h"
#include <deki-editor/EditorTheme.h>
#include <deki-editor/EditorUI.h>
#include <deki-editor/IconsTabler.h>
#include <deki-editor/Localization.h>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace DekiEditor
{

uint32_t ProfilerPanel::GetColorForEvent(const ProfileEvent* event, int depth)
{
    // The category's colour, as the Timeline draws it: a little darker each
    // level down, so nested bars stand apart.
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(ProfilerCategoryColor(event->category));
    const float keep = 1.0f - std::min(depth * 0.07f, 0.5f);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x * keep, c.y * keep, c.z * keep, c.w));
}

void ProfilerPanel::DrawFlameGraph(const ProfileEvent* root, double activeTimeMs)
{
    if (!root || root->children.empty())
    {
        DekiEditor::EmptyStateText(Tr("No data for flame graph"));
        return;
    }

    m_HoveredEvent = nullptr;

    // Total frame time, which sets the horizontal scale. When the root has no
    // duration, its children's durations are summed.
    double frameTimeUs = root->durationUs;
    if (frameTimeUs <= 0)
    {
        for (const auto& child : root->children)
        {
            frameTimeUs += child->durationUs;
        }
    }

    if (frameTimeUs <= 0)
    {
        DekiEditor::EmptyStateText(Tr("No timing data"));
        return;
    }

    float availWidth = ImGui::GetContentRegionAvail().x;
    float fontSize = ImGui::GetFontSize();
    float barHeight = fontSize + 10.0f;
    float spacing = 3.0f;

    // Zoom, in the panel's toolbar style, and what the graph spans.
    auto& ui = EditorUI::Get();
    ui.BeginToolbar();
    if (ui.ToolbarIconButton("##zoomout", ICON_TI_ZOOM_OUT, Tr("Zoom out"), m_FlameGraphZoom > 0.5f))
    {
        m_FlameGraphZoom = std::max(0.5f, m_FlameGraphZoom / 1.5f);
    }
    if (ui.ToolbarIconButton("##zoomin", ICON_TI_ZOOM_IN, Tr("Zoom in"), m_FlameGraphZoom < 10.0f))
    {
        m_FlameGraphZoom = std::min(10.0f, m_FlameGraphZoom * 1.5f);
    }
    if (ui.ToolbarButton(Tr("Reset"), m_FlameGraphZoom != 1.0f || m_FlameGraphScrollX != 0.0f))
    {
        m_FlameGraphZoom = 1.0f;
        m_FlameGraphScrollX = 0.0f;
    }
    ui.EndToolbar();
    char summary[96];
    std::snprintf(summary, sizeof(summary), Tr("Zoom %.1fx   Frame %.2f ms"), m_FlameGraphZoom, frameTimeUs / 1000.0);
    DekiEditor::EmptyStateText(summary);
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().FontScaleDpi * 6.0f));
    availWidth = ImGui::GetContentRegionAvail().x;

    float contentWidth = availWidth * m_FlameGraphZoom;
    double pixelsPerUs = contentWidth / frameTimeUs;

    if (ImGui::BeginChild("FlameGraphContent", ImVec2(-1, -1), ImGuiChildFlags_None,
                          ImGuiWindowFlags_HorizontalScrollbar))
    {
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        // Read before any content is added; bars are placed relative to it.
        ImVec2 basePos = ImGui::GetCursorScreenPos();

        // Deeper levels are not drawn.
        int maxDepth = 15;
        float totalHeight = maxDepth * (barHeight + spacing);

        // Reserves the graph's area so the child window scrolls over it.
        ImGui::InvisibleButton("FlameGraphArea", ImVec2(contentWidth, totalHeight));

        ImVec2 mousePos = ImGui::GetMousePos();

        // Walk the event tree with an explicit stack.
        struct StackEntry
        {
            const ProfileEvent* event;
            double startUs;
            int depth;
        };
        std::vector<StackEntry> stack;

        // The root's children form the bottom row; idle time is left out.
        double currentStartUs = 0;
        for (const auto& child : root->children)
        {
            if (child->isIdleTime)
            {
                continue;
            }
            stack.push_back({ child.get(), currentStartUs, 0 });
            currentStartUs += child->durationUs;
        }

        while (!stack.empty())
        {
            auto entry = stack.back();
            stack.pop_back();

            const ProfileEvent* event = entry.event;
            double startUs = entry.startUs;
            int depth = entry.depth;

            if (depth >= maxDepth)
            {
                continue;
            }

            float x = static_cast<float>(startUs * pixelsPerUs);
            float w = static_cast<float>(event->durationUs * pixelsPerUs);
            float y = depth * (barHeight + spacing);

            // Bars under a pixel wide are skipped, with their children.
            if (w < 1.0f)
            {
                continue;
            }

            float x1 = basePos.x + x;
            float y1 = basePos.y + y;
            float x2 = x1 + w;
            float y2 = y1 + barHeight;

            uint32_t color = GetColorForEvent(event, depth);
            const uint32_t borderColor = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Bg);

            drawList->AddRectFilled(ImVec2(x1, y1), ImVec2(x2, y2), color);
            if (w > 3.0f)
            {
                drawList->AddRect(ImVec2(x1, y1), ImVec2(x2, y2), borderColor);
            }

            // The name only fits on wider bars.
            if (w > 50)
            {
                float textY = y1 + (barHeight - fontSize) * 0.5f;
                ImGui::PushClipRect(ImVec2(x1 + 3, y1), ImVec2(x2 - 3, y2), true);
                drawList->AddText(ImVec2(x1 + 4, textY), ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Bg),
                                  event->name.c_str());
                ImGui::PopClipRect();
            }

            // Hovered: outline the bar and remember it for the tooltip.
            if (mousePos.x >= x1 && mousePos.x < x2 && mousePos.y >= y1 && mousePos.y < y2)
            {
                m_HoveredEvent = event;
                drawList->AddRect(ImVec2(x1, y1), ImVec2(x2, y2),
                                  ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Fg), 0, 0, 2.0f);
            }

            // Children are pushed in reverse so they pop left to right. Each
            // starts where the siblings before it end.
            double childStartUs = startUs;
            for (int i = static_cast<int>(event->children.size()) - 1; i >= 0; i--)
            {
                const auto& child = event->children[i];
                double childStart = startUs;
                for (int j = 0; j < i; j++)
                {
                    childStart += event->children[j]->durationUs;
                }

                if (!child->isIdleTime && child->durationUs > 0)
                {
                    stack.push_back({ child.get(), childStart, depth + 1 });
                }
            }
        }
    }
    ImGui::EndChild();

    if (m_HoveredEvent)
    {
        const double eventMs = m_HoveredEvent->durationUs / 1000.0;
        const float percent = activeTimeMs > 0 ? static_cast<float>(eventMs / activeTimeMs * 100.0) : 0.0f;
        double childrenMs = 0;
        for (const auto& child : m_HoveredEvent->children)
        {
            childrenMs += child->durationUs / 1000.0;
        }
        if (m_HoveredEvent->children.empty())
        {
            DekiEditor::Tooltip(Tr("%s\n%.3f ms, %.1f%% of the frame"), m_HoveredEvent->name.c_str(), eventMs, percent);
        }
        else
        {
            DekiEditor::Tooltip(Tr("%s\n%.3f ms, %.1f%% of the frame\n%.3f ms in itself"), m_HoveredEvent->name.c_str(),
                                eventMs, percent, eventMs - childrenMs);
        }
    }
}

}  // namespace DekiEditor
