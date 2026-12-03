// The Profiler's Timeline: one frame laid out in time. The CPU's events at
// the moments they ran, nested a row deeper each level, and under them a lane
// for each source of work off the CPU (ProfilerSources.h), such as what the
// GPU did and when. The GPU's work for a frame can run on past its end, so
// the view reaches as far as it does, up to one more frame.

#include "ProfilerPanel.h"
#include "EditorApp.h"
#include "services/ProfilingService.h"
#include "imgui.h"
#include <deki-editor/EditorTheme.h>
#include <deki-editor/EditorUI.h>
#include <deki-editor/Localization.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace DekiEditor
{

namespace
{
// Rows past this depth are not drawn.
constexpr int kMostDepth = 16;

int DepthOf(const ProfileEvent* event)
{
    int deepest = 0;
    for (const auto& child : event->children)
    {
        deepest = std::max(deepest, DepthOf(child.get()));
    }
    return deepest + 1;
}

// A colour of its own for each name, the same in every frame.
ImU32 NameColour(const std::string& name)
{
    uint32_t hash = 2166136261u;
    for (char c : name)
    {
        hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
    }
    float r = 0.0f, g = 0.0f, b = 0.0f;
    ImGui::ColorConvertHSVtoRGB(static_cast<float>(hash % 360) / 360.0f, 0.45f, 0.78f, r, g, b);
    return IM_COL32(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255), 255);
}

// `colour` darker by `amount` (0 to 1).
ImU32 Darker(ImU32 colour, float amount)
{
    ImVec4 c = ImGui::ColorConvertU32ToFloat4(colour);
    const float keep = 1.0f - amount;
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x * keep, c.y * keep, c.z * keep, c.w));
}

// A tick every 1, 2 or 5 times a power of ten microseconds, about `want` apart.
double TickStep(double want)
{
    double step = 1.0;
    while (step * 10.0 <= want)
    {
        step *= 10.0;
    }
    if (step * 5.0 <= want)
    {
        return step * 5.0;
    }
    if (step * 2.0 <= want)
    {
        return step * 2.0;
    }
    return step;
}

void FormatMs(char* out, size_t size, double us, double step)
{
    const double ms = us / 1000.0;
    std::snprintf(out, size, step >= 1000.0 ? "%.0f ms" : step >= 100.0 ? "%.1f ms" : "%.2f ms", ms);
}

// A bar with its name inside, where it fits.
void Bar(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 fill, const std::string& name, float inset)
{
    dl->AddRectFilled(a, b, fill, 2.0f);
    if (b.x - a.x > inset * 6.0f)
    {
        dl->PushClipRect(ImVec2(a.x + inset, a.y), ImVec2(b.x - inset, b.y), true);
        const float y = a.y + (b.y - a.y - ImGui::GetTextLineHeight()) * 0.5f;
        dl->AddText(ImVec2(a.x + inset, y), ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Bg), name.c_str());
        dl->PopClipRect();
    }
}
}  // namespace

double ProfilerPanel::SpanBusyMs(const std::deque<ProfilerSpan>& spans, const char* lane, uint64_t t0, uint64_t t1)
{
    std::vector<std::pair<uint64_t, uint64_t>> in;
    for (const ProfilerSpan& span : spans)
    {
        if (span.lane == lane && span.endUs > t0 && span.startUs < t1)
        {
            in.emplace_back(std::max(span.startUs, t0), std::min(span.endUs, t1));
        }
    }
    std::sort(in.begin(), in.end());
    uint64_t busy = 0;
    uint64_t reached = 0;
    for (const auto& [start, end] : in)
    {
        const uint64_t from = std::max(start, reached);
        if (end > from)
        {
            busy += end - from;
        }
        reached = std::max(reached, end);
    }
    return busy / 1000.0;
}

uint64_t ProfilerPanel::NewestSpanEnd(const std::deque<ProfilerSpan>& spans)
{
    uint64_t newest = 0;
    for (const ProfilerSpan& span : spans)
    {
        newest = std::max(newest, span.endUs);
    }
    return newest;
}

void ProfilerPanel::DrawTimeline(const FrameData& frame, float frameBudgetMs)
{
    const ProfileEvent* root = frame.rootEvent.get();
    if (!root || root->durationUs == 0)
    {
        DekiEditor::EmptyStateText(Tr("No timing was recorded for this frame."));
        return;
    }
    const auto& spans = ProfilingService::Get().GetSpans();
    const uint64_t t0 = root->startTimeUs;
    const uint64_t t1 = t0 + root->durationUs;

    // The work off the CPU in this frame, by lane, and how far past its end
    // it runs (up to one more frame).
    uint64_t end = t1;
    std::vector<std::string> lanes;
    for (const ProfilerSpan& span : spans)
    {
        if (span.startUs < t1 && span.endUs > t0)
        {
            end = std::max(end, span.endUs);
            if (std::find(lanes.begin(), lanes.end(), span.lane) == lanes.end())
            {
                lanes.push_back(span.lane);
            }
        }
    }
    end = std::min(end, t1 + root->durationUs);
    const double fullUs = static_cast<double>(end - t0);

    // Layout: a label column, then the track; the axis on top, the CPU's
    // rows, then a row for each lane.
    const float pad = m_App->Dpi(12.0f);
    const float labelW = m_App->Dpi(56.0f);
    const float rowH = m_App->Dpi(20.0f);
    const float axisH = m_App->Dpi(22.0f);
    const float gap = m_App->Dpi(10.0f);
    const float inset = m_App->Dpi(4.0f);
    const int cpuRows = std::max(1, std::min(DepthOf(root) - 1, kMostDepth));
    const int laneRows = std::max(1, static_cast<int>(lanes.size()));

    ImGui::Dummy(ImVec2(0.0f, m_App->Dpi(6.0f)));
    const ImVec2 origin(ImGui::GetCursorScreenPos().x + pad, ImGui::GetCursorScreenPos().y);
    const float width = std::max(ImGui::GetContentRegionAvail().x - pad * 2.0f, labelW + m_App->Dpi(60.0f));
    const float height = axisH + cpuRows * rowH + gap + laneRows * rowH + m_App->Dpi(4.0f);
    const ImVec2 trackMin(origin.x + labelW, origin.y);
    const ImVec2 trackMax(origin.x + width, origin.y + height);
    const float trackW = trackMax.x - trackMin.x;

    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##timeline", ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetMousePos();

    // Zoom about the mouse with the wheel, pan by dragging, fit with a
    // double-click.
    m_TimelineZoom = std::clamp(m_TimelineZoom, 1.0f, 400.0f);
    double visible = fullUs / m_TimelineZoom;
    if (hovered && ImGui::GetIO().MouseWheel != 0.0f && mouse.x >= trackMin.x)
    {
        const double f = std::clamp((mouse.x - trackMin.x) / trackW, 0.0f, 1.0f);
        const double at = m_TimelineStartUs + f * visible;
        m_TimelineZoom = std::clamp(m_TimelineZoom * std::pow(1.25f, ImGui::GetIO().MouseWheel), 1.0f, 400.0f);
        visible = fullUs / m_TimelineZoom;
        m_TimelineStartUs = at - f * visible;
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
    {
        m_TimelineStartUs -= ImGui::GetIO().MouseDelta.x / trackW * visible;
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        m_TimelineZoom = 1.0f;
        visible = fullUs;
        m_TimelineStartUs = 0.0;
    }
    m_TimelineStartUs = std::clamp(m_TimelineStartUs, 0.0, std::max(0.0, fullUs - visible));
    const double viewStart = m_TimelineStartUs;
    const auto xFor = [&](double us) { return trackMin.x + static_cast<float>((us - viewStart) / visible) * trackW; };
    const auto xAt = [&](uint64_t abs) { return xFor(static_cast<double>(abs) - static_cast<double>(t0)); };

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 dim = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Dim);
    const ImU32 grid = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Line);
    const ImU32 track = ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Bg2);
    const float rowsTop = origin.y + axisH;
    const float lanesTop = rowsTop + cpuRows * rowH + gap;
    dl->AddRectFilled(ImVec2(trackMin.x, rowsTop), ImVec2(trackMax.x, rowsTop + cpuRows * rowH), track,
                      m_App->Dpi(3.0f));
    dl->AddRectFilled(ImVec2(trackMin.x, lanesTop), ImVec2(trackMax.x, lanesTop + laneRows * rowH), track,
                      m_App->Dpi(3.0f));

    // Labels.
    const float textH = ImGui::GetTextLineHeight();
    dl->AddText(ImVec2(origin.x, rowsTop + (rowH - textH) * 0.5f), dim, Tr("CPU"));
    for (int i = 0; i < static_cast<int>(lanes.size()); ++i)
    {
        dl->AddText(ImVec2(origin.x, lanesTop + i * rowH + (rowH - textH) * 0.5f), dim, lanes[i].c_str());
    }
    if (lanes.empty())
    {
        dl->AddText(ImVec2(origin.x, lanesTop + (rowH - textH) * 0.5f), dim, Tr("GPU"));
    }

    dl->PushClipRect(trackMin, trackMax, true);

    // The axis: ticks with their time from the frame's start, and lines down.
    const double step = TickStep(visible * m_App->Dpi(120.0f) / trackW);
    for (double us = std::ceil(viewStart / step) * step; us <= viewStart + visible; us += step)
    {
        const float x = xFor(us);
        dl->AddLine(ImVec2(x, origin.y + axisH - m_App->Dpi(5.0f)), ImVec2(x, trackMax.y), grid);
        char label[32];
        FormatMs(label, sizeof(label), us, step);
        dl->AddText(ImVec2(x + m_App->Dpi(3.0f), origin.y + (axisH - textH) * 0.5f - m_App->Dpi(2.0f)), dim, label);
    }
    // The budget, and where the frame ended.
    const float budgetX = xFor(frameBudgetMs * 1000.0);
    dl->AddLine(ImVec2(budgetX, origin.y), ImVec2(budgetX, trackMax.y),
                ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Amber), 1.0f);
    const float endX = xAt(t1);
    dl->AddLine(ImVec2(endX, origin.y), ImVec2(endX, trackMax.y),
                ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Accent), 1.0f);

    // The CPU's events, a row a level, each at the moment it ran.
    const ProfileEvent* hoveredEvent = nullptr;
    int hoveredDepth = 0;
    const auto drawEvents = [&](auto&& self, const ProfileEvent* parent, int depth) -> void
    {
        if (depth >= cpuRows)
        {
            return;
        }
        const float y0 = rowsTop + depth * rowH + 1.0f;
        const float y1 = y0 + rowH - 2.0f;
        for (const auto& child : parent->children)
        {
            const ProfileEvent* e = child.get();
            float x0 = xAt(e->startTimeUs);
            float x1 = xAt(e->startTimeUs + e->durationUs);
            if (x1 < trackMin.x || x0 > trackMax.x)
            {
                continue;  // and everything inside it
            }
            x1 = std::max(x1, x0 + 1.0f);
            const ImU32 fill = e->isIdleTime ? ImGui::ColorConvertFloat4ToU32(DekiEditor::Palette::Line3)
                                             : Darker(ProfilerCategoryColor(e->category), depth * 0.07f);
            Bar(dl, ImVec2(x0, y0), ImVec2(x1, y1), fill, e->name, inset);
            if (hovered && mouse.x >= x0 && mouse.x < x1 && mouse.y >= y0 && mouse.y < y1)
            {
                hoveredEvent = e;
                hoveredDepth = depth;
            }
            self(self, e, depth + 1);
        }
    };
    drawEvents(drawEvents, root, 0);

    // The work off the CPU, a row a lane.
    const ProfilerSpan* hoveredSpan = nullptr;
    for (const ProfilerSpan& span : spans)
    {
        if (span.endUs <= t0 || span.startUs >= end)
        {
            continue;
        }
        const auto lane = std::find(lanes.begin(), lanes.end(), span.lane);
        if (lane == lanes.end())
        {
            continue;
        }
        const float y0 = lanesTop + static_cast<float>(lane - lanes.begin()) * rowH + 1.0f;
        const float y1 = y0 + rowH - 2.0f;
        const float x0 = xAt(span.startUs);
        const float x1 = std::max(xAt(span.endUs), x0 + 1.0f);
        if (x1 < trackMin.x || x0 > trackMax.x)
        {
            continue;
        }
        Bar(dl, ImVec2(x0, y0), ImVec2(x1, y1), NameColour(span.name), span.name, inset);
        if (hovered && mouse.x >= x0 && mouse.x < x1 && mouse.y >= y0 && mouse.y < y1)
        {
            hoveredSpan = &span;
        }
    }
    if (lanes.empty())
    {
        const char* none = spans.empty() ? Tr("No GPU work timed: it is, on desktop OpenGL 3.3, while recording.")
                                         : Tr("None in this frame.");
        dl->AddText(ImVec2(trackMin.x + inset, lanesTop + (rowH - textH) * 0.5f), dim, none);
    }
    dl->PopClipRect();

    if (hoveredEvent)
    {
        DekiEditor::Tooltip(Tr("%s\n%.3f ms, from %.3f ms\n%s"), hoveredEvent->name.c_str(),
                            hoveredEvent->durationUs / 1000.0, (hoveredEvent->startTimeUs - t0) / 1000.0,
                            hoveredEvent->isIdleTime ? Tr("idle") : hoveredEvent->category.c_str());
        (void)hoveredDepth;
    }
    else if (hoveredSpan)
    {
        DekiEditor::Tooltip(Tr("%s\n%.3f ms, from %.3f ms\n%s"), hoveredSpan->name.c_str(),
                            (hoveredSpan->endUs - hoveredSpan->startUs) / 1000.0,
                            (static_cast<double>(hoveredSpan->startUs) - static_cast<double>(t0)) / 1000.0,
                            hoveredSpan->lane.c_str());
    }

    // Under it: what it sums to, and how to move about.
    ImGui::SetCursorScreenPos(ImVec2(origin.x, trackMax.y + m_App->Dpi(8.0f)));
    const double cpuMs = frame.totalTimeMs - frame.idleTimeMs;
    if (!lanes.empty())
    {
        ImGui::TextColored(DekiEditor::Palette::Dim, Tr("CPU %.2f ms   GPU busy %.2f ms"), cpuMs,
                           SpanBusyMs(spans, "GPU", t0, t1));
    }
    else
    {
        ImGui::TextColored(DekiEditor::Palette::Dim, Tr("CPU %.2f ms"), cpuMs);
    }
    ImGui::SameLine(0.0f, m_App->Dpi(20.0f));
    ImGui::TextColored(DekiEditor::Palette::Dim, "%s", Tr("Wheel to zoom, drag to pan, double-click to fit."));
}

}  // namespace DekiEditor
