#include <deki-editor/ProfilerSources.h>

#include <algorithm>
#include <chrono>
#include <mutex>

namespace DekiEditor
{

namespace
{
struct Sources
{
    std::mutex mutex;
    std::vector<ProfilerSource*> list;
    bool recording = false;
};

Sources& All()
{
    static Sources s_Sources;
    return s_Sources;
}
}  // namespace

uint64_t ProfilerClockUs()
{
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void AddProfilerSource(ProfilerSource* source)
{
    if (!source)
    {
        return;
    }
    Sources& all = All();
    std::lock_guard<std::mutex> lock(all.mutex);
    if (std::find(all.list.begin(), all.list.end(), source) == all.list.end())
    {
        all.list.push_back(source);
        source->SetRecording(all.recording);
    }
}

void RemoveProfilerSource(ProfilerSource* source)
{
    Sources& all = All();
    std::lock_guard<std::mutex> lock(all.mutex);
    all.list.erase(std::remove(all.list.begin(), all.list.end(), source), all.list.end());
}

void SetProfilerSourcesRecording(bool recording)
{
    Sources& all = All();
    std::lock_guard<std::mutex> lock(all.mutex);
    if (all.recording == recording)
    {
        return;
    }
    all.recording = recording;
    for (ProfilerSource* source : all.list)
    {
        source->SetRecording(recording);
    }
}

void CollectProfilerSpans(std::vector<ProfilerSpan>& out)
{
    Sources& all = All();
    std::lock_guard<std::mutex> lock(all.mutex);
    for (ProfilerSource* source : all.list)
    {
        const size_t first = out.size();
        source->Collect(out);
        for (size_t i = first; i < out.size(); ++i)
        {
            out[i].lane = source->Lane();
        }
    }
}

}  // namespace DekiEditor
