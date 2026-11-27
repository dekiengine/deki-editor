#pragma once

#include "IPanel.h"

#include <deki-editor/ProfilerSources.h>

#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <cstdint>
#include <deque>

namespace DekiEditor
{

class EditorApp;
struct ProfileEvent;
struct FrameData;

enum class ProfilerViewMode
{
    Timeline,   // one frame's CPU work and GPU work, where each ran
    Hierarchy,  // tree of the call hierarchy
    Flat,       // flat list of totals, sorted by time
    FlameGraph,
    Memory  // memory allocation timeline
};

// One frame's numbers, copied for drawing the stacked timeline bars.
struct DisplayFrameData
{
    uint64_t frameNumber;
    double activeTimeMs;
    double totalTimeMs;
    std::map<std::string, double> categoryTimeMs;  // one stacked segment each
    double gpuMs = -1.0;                           // the GPU busy while it ran; -1 not in yet
};

// The colour of a category of events, in the bars, the legend and the timeline.
uint32_t ProfilerCategoryColor(const std::string& category);

// Unity-style profiler panel: a frame timeline and a breakdown of the
// selected frame.
class ProfilerPanel : public IPanel
{
public:
    const char* Id() const override { return "Profiler"; }
    ProfilerPanel(EditorApp* app);
    ~ProfilerPanel() = default;

    void Draw();

    // Called by EditorApp
    void OnPlayModePaused();
    void OnPlayModeResumed();

private:
    void DrawToolbar(float frameBudgetMs, int targetFps);
    void DrawFrameTimeline(float frameBudgetMs);
    void DrawHierarchyView(const ProfileEvent* root, double activeTimeMs);
    void DrawFlatView(const ProfileEvent* root, double activeTimeMs);
    void DrawFlameGraph(const ProfileEvent* root, double activeTimeMs);
    void DrawTimeline(const FrameData& frame, float frameBudgetMs);
    void DrawMemoryView();
    void RefreshDisplayBuffer();

    // Flame graph
    uint32_t GetColorForEvent(const ProfileEvent* event, int depth);

    // How long the spans in `lane` kept it busy between t0 and t1, in ms,
    // overlapping spans counted once.
    static double SpanBusyMs(const std::deque<ProfilerSpan>& spans, const char* lane, uint64_t t0, uint64_t t1);
    // When the newest span ends: the frames ending after it may not have
    // their GPU work in yet. 0 with none.
    static uint64_t NewestSpanEnd(const std::deque<ProfilerSpan>& spans);

    EditorApp* m_App;
    bool m_IsPaused = false;
    int m_SelectedFrame = -1;  // -1 = none; shows the latest frame

    ProfilerViewMode m_ViewMode = ProfilerViewMode::Timeline;
    std::string m_SearchFilter;

    // Flame graph state
    float m_FlameGraphZoom = 1.0f;
    float m_FlameGraphScrollX = 0.0f;
    const ProfileEvent* m_HoveredEvent = nullptr;

    // Timeline: how far in (1 the whole frame), and where the view starts,
    // in microseconds from the frame's start.
    float m_TimelineZoom = 1.0f;
    double m_TimelineStartUs = 0.0;

    // The displayed data refreshes once a second, in one batch
    std::chrono::steady_clock::time_point m_LastRefreshTime;
    static constexpr float kRefreshIntervalSeconds = 1.0f;
    std::vector<DisplayFrameData> m_DisplayBuffer;
    uint64_t m_CurrentFrameNumber = 0;  // updates only with each batch
};

}  // namespace DekiEditor
