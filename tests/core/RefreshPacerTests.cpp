// How often a game runs where a browser calls it once a screen refresh.
#include "RefreshPacer.h"

#include <gtest/gtest.h>

#include <set>

namespace
{

constexpr uint32_t k60Fps = 1000000u / 60u;

struct Run
{
    int frames = 0;
    // The different numbers of refreshes frames were apart.
    std::set<int> gaps;
};

/// `seconds` of refreshes at `hz`, each up to a millisecond early or late,
/// after a first second for the pacer to learn the screen.
Run RunAt(float hz, uint32_t targetUs, int seconds = 10)
{
    Deki::RefreshPacer pacer;
    Run run;
    const int warmUp = static_cast<int>(hz);
    const int refreshes = static_cast<int>(hz * static_cast<float>(seconds));
    int last = -1;
    for (int i = 0; i < warmUp + refreshes; ++i)
    {
        const int wobbleUs = (i * 7919) % 2001 - 1000;
        const double at = 1000000.0 + i * 1000000.0 / hz + wobbleUs;
        const bool ran = pacer.OnRefresh(static_cast<uint64_t>(at), targetUs);
        if (i < warmUp || !ran)
        {
            continue;
        }
        ++run.frames;
        if (last >= 0)
        {
            run.gaps.insert(i - last);
        }
        last = i;
    }
    return run;
}

TEST(RefreshPacer, RunsEveryRefreshOfAScreenAtTheTarget)
{
    for (const float hz : { 59.94f, 60.0f, 60.5f, 75.0f })
    {
        EXPECT_EQ(RunAt(hz, k60Fps).gaps, std::set<int>{ 1 }) << hz;
    }
}

TEST(RefreshPacer, RunsEverySecondRefreshOfAFastScreen)
{
    for (const float hz : { 120.0f, 144.0f })
    {
        EXPECT_EQ(RunAt(hz, k60Fps).gaps, std::set<int>{ 2 }) << hz;
    }
    EXPECT_EQ(RunAt(240.0f, k60Fps).gaps, std::set<int>{ 4 });
    EXPECT_EQ(RunAt(60.0f, 1000000u / 30u).gaps, std::set<int>{ 2 });
}

TEST(RefreshPacer, StaysOnOneNumberRightBetweenTwo)
{
    EXPECT_EQ(RunAt(90.0f, k60Fps).gaps.size(), 1u);
}

TEST(RefreshPacer, AGameTooSlowForTheScreenRunsOnEveryCall)
{
    // 30 calls a second, all that a slow frame leaves time for.
    EXPECT_EQ(RunAt(30.0f, k60Fps).gaps, std::set<int>{ 1 });
}

TEST(RefreshPacer, AHiddenPageDoesNotChangeTheRate)
{
    Deki::RefreshPacer pacer;
    uint64_t now = 1000000;
    for (int i = 0; i < 240; ++i)
    {
        pacer.OnRefresh(now += 8333, k60Fps);
    }
    now += 60000000;
    pacer.OnRefresh(now, k60Fps);
    int ran = 0;
    for (int i = 0; i < 120; ++i)
    {
        ran += pacer.OnRefresh(now += 8333, k60Fps) ? 1 : 0;
    }
    // Within a few frames of the 60 that one second has.
    EXPECT_NEAR(ran, 60, 12);
}

}  // namespace
