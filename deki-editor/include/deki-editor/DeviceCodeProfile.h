#pragma once

// DeviceCodeProfile: which functions a board's processor spends its frames
// in. A board answers the line "DEKI:SAMPLE <microseconds>" (the ESP32 HAL
// does: deki-esp32-integration's ESP32ScreenCapture.cpp has the protocol): for
// twelve seconds it notes, 2500 times a second, the instruction the game is
// at, then sends those noted in frames that took at least that long, each
// address with how often it was seen. The firmware the editor built has the
// names: its compiler's addr2line turns each address into a function.
//
// Where the Render Profiler times what the renderer was told to time (each
// object, each kind of drawing), this sees everything, timed or not: the
// renderer's own bookkeeping, the C library, the game's code.

#include <deki-editor/EditorExport.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace DekiEditor
{

/// One place the processor was seen at: the instruction, the address the
/// function it is in returns to, and how many times.
struct DeviceCodeSample
{
    uint32_t address = 0;
    uint32_t returnsTo = 0;
    uint32_t count = 0;
};

struct DeviceCodeSamples
{
    // samples in the frames asked for
    int kept = 0;
    // samples in every frame
    int total = 0;
    // frames that took at least as long as asked
    int slowFrames = 0;
    // frames seen
    int frames = 0;
    // between two samples
    int periodUs = 0;
    std::vector<DeviceCodeSample> samples;
};

/// One function, and how much of a frame went to it.
struct DeviceCodeRow
{
    // as the compiler names it, arguments left off
    std::string function;
    // for a C library function (memcpy): who called it
    std::string calledFrom;
    double msPerFrame = 0.0;
    // of the frames' time
    double percent = 0.0;
};

/// The names of an address: the function it is in, innermost first when
/// that one was inlined into another.
using DeviceCodeNames = std::map<uint32_t, std::vector<std::string>>;

/// Reads the board's answer. False with `error` when there is none or it is
/// cut short.
DEKI_EDITOR_API bool ParseDeviceCodeSamples(const std::string& received, DeviceCodeSamples& samples,
                                            std::string& error);

/// Asks the board on `port` and waits for its answer (about a quarter of a
/// minute). `slowerThanMs` 0 is every frame. Blocks: call it off the main
/// thread.
DEKI_EDITOR_API bool QueryDeviceCodeSamples(const std::string& port, double slowerThanMs, DeviceCodeSamples& samples,
                                            std::string& error);

/// Reads addr2line's output for `-f -i -a`: an address line ("0x4000abcd"),
/// then a function line and a file line for it and for each function it was
/// inlined into.
DEKI_EDITOR_API void ParseAddr2Line(const std::string& output, DeviceCodeNames& names);

/// The firmware built in `buildDirectory` (searched a few folders deep) and
/// the addr2line of the compiler that built it, from its CMakeCache.txt.
DEKI_EDITOR_API bool FindCodeNamer(const std::string& buildDirectory, std::string& addr2line, std::string& firmware,
                                   std::string& error);

/// Names every address in `samples` with `addr2line` and `firmware`.
DEKI_EDITOR_API bool NameDeviceCode(const std::string& addr2line, const std::string& firmware,
                                    const DeviceCodeSamples& samples, DeviceCodeNames& names, std::string& error);

/// The samples by function, most time first. A function inlined into another
/// counts for the one it is in; a C library function is listed once for each
/// function that called it.
DEKI_EDITOR_API std::vector<DeviceCodeRow> SummariseDeviceCode(const DeviceCodeSamples& samples,
                                                               const DeviceCodeNames& names);

}
