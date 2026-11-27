#pragma once

// Work the editor's Profiler cannot see on the CPU, such as what a GPU did,
// handed to it by packages, to draw in its timeline beside the CPU's.
//
// A package adds a source when it loads and removes it before it unloads.
// While the Profiler records, the source is told so, and once a frame the
// Profiler takes the spans it finished since. Spans are on ProfilerClockUs's
// clock, the clock of the Profiler's own frames and events, so they line up
// with the CPU's work whenever they come in.

#include "EditorExport.h"

#include <cstdint>
#include <string>
#include <vector>

namespace DekiEditor
{

/// One piece of work, from startUs to endUs on ProfilerClockUs's clock.
struct ProfilerSpan
{
    std::string lane;  // filled in from the source's Lane
    std::string name;
    uint64_t startUs = 0;
    uint64_t endUs = 0;
};

/// Something that times work off the CPU.
class DEKI_EDITOR_API ProfilerSource
{
public:
    virtual ~ProfilerSource() = default;

    /// The lane its spans are drawn in, such as "GPU".
    virtual const char* Lane() const = 0;
    /// Whether the Profiler records: time the work only while it does.
    virtual void SetRecording(bool recording) = 0;
    /// Appends the spans finished since the last call. Their lane is filled
    /// in after.
    virtual void Collect(std::vector<ProfilerSpan>& out) = 0;
};

/// Microseconds on a steady clock (std::chrono::steady_clock): the clock of
/// the Profiler's frames and events.
DEKI_EDITOR_API uint64_t ProfilerClockUs();

/// Adds a source, telling it at once whether the Profiler records.
DEKI_EDITOR_API void AddProfilerSource(ProfilerSource* source);
/// Removes a source; call it before the source is destroyed.
DEKI_EDITOR_API void RemoveProfilerSource(ProfilerSource* source);

/// For the Profiler: tells every source whether it records.
DEKI_EDITOR_API void SetProfilerSourcesRecording(bool recording);
/// For the Profiler: every source's spans finished since the last call.
DEKI_EDITOR_API void CollectProfilerSpans(std::vector<ProfilerSpan>& out);

}  // namespace DekiEditor
