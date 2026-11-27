// What a package's source of work off the CPU (ProfilerSources.h) is
// promised: told at once whether the Profiler records, told when that
// changes, its spans handed over with its lane, and never called once removed.

#include <deki-editor/ProfilerSources.h>

#include <gtest/gtest.h>

#include <vector>

namespace
{

using namespace DekiEditor;

class FakeSource : public ProfilerSource
{
public:
    const char* Lane() const override { return "GPU"; }
    void SetRecording(bool on) override
    {
        recording = on;
        ++told;
    }
    void Collect(std::vector<ProfilerSpan>& out) override
    {
        ++collected;
        ProfilerSpan span;
        span.name = "3D meshes";
        span.startUs = 10;
        span.endUs = 30;
        out.push_back(span);
    }

    bool recording = false;
    int told = 0;
    int collected = 0;
};

TEST(ProfilerSources, ASourceIsToldWhetherTheProfilerRecords)
{
    SetProfilerSourcesRecording(true);
    FakeSource source;
    AddProfilerSource(&source);
    EXPECT_TRUE(source.recording) << "told at once";
    SetProfilerSourcesRecording(false);
    EXPECT_FALSE(source.recording);
    SetProfilerSourcesRecording(false);
    EXPECT_EQ(source.told, 2) << "told only of a change";
    RemoveProfilerSource(&source);
}

TEST(ProfilerSources, SpansComeWithTheirLane)
{
    FakeSource source;
    AddProfilerSource(&source);
    AddProfilerSource(&source);  // once only
    std::vector<ProfilerSpan> spans;
    CollectProfilerSpans(spans);
    ASSERT_EQ(spans.size(), 1u);
    EXPECT_EQ(spans[0].lane, "GPU");
    EXPECT_EQ(spans[0].name, "3D meshes");
    EXPECT_EQ(spans[0].endUs - spans[0].startUs, 20u);

    RemoveProfilerSource(&source);
    spans.clear();
    CollectProfilerSpans(spans);
    EXPECT_TRUE(spans.empty());
    EXPECT_EQ(source.collected, 1) << "never called once removed";
}

TEST(ProfilerSources, TheClockMovesForward)
{
    const uint64_t a = ProfilerClockUs();
    const uint64_t b = ProfilerClockUs();
    EXPECT_LE(a, b);
    EXPECT_GT(a, 0u);
}

}  // namespace
