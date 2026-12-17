#pragma once

// DeviceScreenshot: the frame a board is showing, fetched over its serial
// port. A board answers the line "DEKI:SCREENSHOT" with its framebuffer (the
// ESP32 HAL does: deki-esp32-integration's ESP32ScreenCapture.h has the
// protocol), so what the hardware really drew can be looked at, which the
// editor's play mode cannot show.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "MemoryReport.h"

namespace DekiEditor
{

struct DeviceFrame
{
    int width = 0;
    int height = 0;
    std::string format;         // as the board names it: RGB565, ARGB8888, ...
    std::vector<uint8_t> rgba;  // width * height * 4, opaque
};

/// Reads a board's answer (everything it sent after the request; log lines
/// around the answer are skipped). False, with why, when there is no complete
/// answer, the board reported an error, the data is cut short or its CRC does
/// not match, or the format is one this cannot read.
bool ParseDeviceScreenshot(const std::string& received, DeviceFrame& frame, std::string& error);

/// For an answer in numbered lines (DEKI:SCREENSHOT:BEGIN ... numbered): the
/// lines, by index, that have not come whole yet. Empty for one that has them
/// all, or is not numbered.
std::vector<size_t> MissingScreenshotLines(const std::string& received);

/// Opens `port`, asks for the frame and waits up to `timeoutMs` for it,
/// asking again for the lines that came damaged. The
/// port is opened without raising DTR or RTS, which would reset an ESP32.
/// Blocks: call it off the main thread.
bool CaptureDeviceScreenshot(const std::string& port, int timeoutMs, DeviceFrame& frame, std::string& error);

/// Reads a board's answer to "DEKI:STATS": one line of name=value pairs
/// (fps, frameMs, updateMs, renderMs, presentMs, frames, internalFree,
/// externalFree, and frameMode "whole" or "strips" with bandRows, the strip
/// height), averaged over the last second or so.
bool ParseDeviceStats(const std::string& received, std::map<std::string, std::string>& stats, std::string& error);

/// Asks the board on `port` for its frame statistics. Blocks: call it off the
/// main thread.
bool QueryDeviceStats(const std::string& port, int timeoutMs, std::map<std::string, std::string>& stats,
                      std::string& error);

/// Asks the board on `port` where its memory is ("DEKI:MEMORY"): each region's
/// use, peak and free space, and each call site's bytes. Blocks: call it off
/// the main thread.
bool QueryDeviceMemory(const std::string& port, int timeoutMs, MemoryReport& report, std::string& error);

/// A tap or a drag on a board's screen, in its pixels (ESP32ScreenCapture.h
/// has the protocol). From x, y to toX, toY in `ms`; `times` there and back by
/// turns.
struct DeviceTouch
{
    int x = 0, y = 0;
    int toX = 0, toY = 0;
    int ms = 60;
    int times = 1;
};

/// The line asking for it, and what the board answered: how long it takes.
std::string TouchRequest(const DeviceTouch& touch);
bool ParseTouchAnswer(const std::string& received, int& lastsMs, std::string& error);

/// Has the board on `port` play it; returns once it has started. Blocks: call
/// it off the main thread.
bool TouchDevice(const std::string& port, int timeoutMs, const DeviceTouch& touch, int& lastsMs, std::string& error);

}  // namespace DekiEditor
