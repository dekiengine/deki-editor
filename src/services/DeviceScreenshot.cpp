#include "DeviceScreenshot.h"

#include <deki-editor/SerialPorts.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <sstream>
#include <string_view>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace DekiEditor
{

namespace
{

constexpr const char* kBegin = "DEKI:SCREENSHOT:BEGIN";
constexpr const char* kEnd = "DEKI:SCREENSHOT:END";
constexpr const char* kError = "DEKI:SCREENSHOT:ERROR";
constexpr const char* kBaud = "DEKI:SCREENSHOT:BAUD ";

// The rate a frame is asked for at: 115200 takes minutes for a big screen.
// A CH340 bridge loses a few characters a frame even here (at 2 Mbaud,
// many): the frame comes in numbered lines, and the damaged ones are asked
// for again. A board on the chip's own USB port, or with older firmware,
// ignores the rate.
constexpr unsigned kFastBaud = 921600;

// The CRC-32 of zlib and the ESP32's ROM: `seed` is a CRC the bytes continue
// from, 0 to begin one.
uint32_t Crc32(const uint8_t* data, size_t size, uint32_t seed = 0)
{
    uint32_t crc = ~seed;
    for (size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b)
        {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

int Base64Value(char c)
{
    if (c >= 'A' && c <= 'Z')
    {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z')
    {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9')
    {
        return c - '0' + 52;
    }
    if (c == '+')
    {
        return 62;
    }
    if (c == '/')
    {
        return 63;
    }
    return -1;
}

// One line of base64 appended to `out`; false on a character that is not one.
bool DecodeBase64Line(std::string_view line, std::vector<uint8_t>& out)
{
    uint32_t bits = 0;
    int count = 0;
    for (char c : line)
    {
        if (c == '=')
        {
            break;
        }
        const int v = Base64Value(c);
        if (v < 0)
        {
            return false;
        }
        bits = (bits << 6) | static_cast<uint32_t>(v);
        count += 6;
        if (count >= 8)
        {
            count -= 8;
            out.push_back(static_cast<uint8_t>((bits >> count) & 0xFF));
        }
    }
    return true;
}

size_t BytesPerPixel(const std::string& format)
{
    if (format == "RGB565" || format == "RGB565_BE")
    {
        return 2;
    }
    if (format == "RGB888" || format == "RGB565A8" || format == "RGB565A8_BE")
    {
        return 3;
    }
    if (format == "ARGB8888")
    {
        return 4;
    }
    return 0;
}

// A frame goes in lines of 72 bytes.
constexpr size_t kLineBytes = 72;

// The line after `begin` ends where, npos while it is not whole.
size_t LineEnd(const std::string& text, size_t begin)
{
    return begin == std::string::npos ? std::string::npos : text.find('\n', begin);
}

// Whether the answer that begins at `begin` (its BEGIN line) is in numbered
// lines: "DEKI:SCREENSHOT:BEGIN 1024 600 RGB565 1228800 numbered".
bool IsNumbered(const std::string& text, size_t begin)
{
    const size_t end = LineEnd(text, begin);
    if (end == std::string::npos)
    {
        return false;
    }
    std::istringstream header(text.substr(begin + std::strlen(kBegin), end - begin - std::strlen(kBegin)));
    std::string word;
    std::string last;
    while (header >> word)
    {
        last = word;
    }
    return last == "numbered";
}

// The bytes the header at `begin` gives, 0 when it cannot be read.
size_t HeaderBytes(const std::string& text, size_t begin)
{
    const size_t end = LineEnd(text, begin);
    if (end == std::string::npos)
    {
        return 0;
    }
    std::istringstream header(text.substr(begin + std::strlen(kBegin), end - begin - std::strlen(kBegin)));
    int width = 0;
    int height = 0;
    std::string format;
    size_t bytes = 0;
    return (header >> width >> height >> format >> bytes) ? bytes : 0;
}

// The lines of a numbered answer that came whole, each put in its place, the
// ones sent again too: `~<index>:<base64>:<check>`, the check the low 16 bits
// of the CRC-32 of the line's bytes begun from its index. A line a character
// went missing from fails it, or does not decode to its length, and is left
// out; `have` says which lines are in.
void CollectNumberedLines(const std::string& text, size_t from, size_t bytes, std::vector<uint8_t>& data,
                          std::vector<bool>& have)
{
    const size_t lines = (bytes + kLineBytes - 1) / kLineBytes;
    data.assign(bytes, 0);
    have.assign(lines, false);
    std::vector<uint8_t> decoded;
    size_t at = from;
    while (at < text.size())
    {
        const size_t eol = text.find('\n', at);
        if (eol == std::string::npos)
        {
            break;
        }
        std::string_view line(text.data() + at, eol - at);
        at = eol + 1;
        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        if (line.empty() || line.front() != '~')
        {
            continue;
        }
        const size_t first = line.find(':');
        const size_t last = line.rfind(':');
        if (first == std::string_view::npos || last <= first || first < 2 || first > 8 || line.size() - last != 5)
        {
            continue;
        }
        size_t index = 0;
        bool number = true;
        for (size_t i = 1; i < first; ++i)
        {
            number = number && line[i] >= '0' && line[i] <= '9';
            index = index * 10 + static_cast<size_t>(line[i] - '0');
        }
        char* checkEnd = nullptr;
        const std::string checkText(line.substr(last + 1));
        const unsigned long check = std::strtoul(checkText.c_str(), &checkEnd, 16);
        if (!number || index >= lines || have[index] || checkEnd != checkText.c_str() + checkText.size())
        {
            continue;
        }
        const size_t size = std::min(kLineBytes, bytes - index * kLineBytes);
        decoded.clear();
        if (!DecodeBase64Line(line.substr(first + 1, last - first - 1), decoded) || decoded.size() != size ||
            (Crc32(decoded.data(), size, static_cast<uint32_t>(index)) & 0xFFFFu) != check)
        {
            continue;
        }
        std::copy(decoded.begin(), decoded.end(), data.begin() + static_cast<std::ptrdiff_t>(index * kLineBytes));
        have[index] = true;
    }
}

}  // namespace

std::vector<size_t> MissingScreenshotLines(const std::string& received)
{
    std::vector<size_t> missing;
    const size_t begin = received.rfind(kBegin);
    const size_t headerEnd = LineEnd(received, begin);
    const size_t bytes = begin == std::string::npos ? 0 : HeaderBytes(received, begin);
    if (headerEnd == std::string::npos || bytes == 0 || !IsNumbered(received, begin))
    {
        return missing;
    }
    std::vector<uint8_t> data;
    std::vector<bool> have;
    CollectNumberedLines(received, headerEnd + 1, bytes, data, have);
    for (size_t i = 0; i < have.size(); ++i)
    {
        if (!have[i])
        {
            missing.push_back(i);
        }
    }
    return missing;
}

bool ParseDeviceScreenshot(const std::string& received, DeviceFrame& frame, std::string& error)
{
    // The last answer: a board that answered twice (a request sent twice)
    // sends two, and only the last can be complete.
    const size_t begin = received.rfind(kBegin);
    if (begin == std::string::npos)
    {
        const size_t failed = received.rfind(kError);
        if (failed != std::string::npos)
        {
            const size_t start = failed + std::strlen(kError);
            const size_t end = received.find_first_of("\r\n", start);
            std::string why = received.substr(start, end == std::string::npos ? std::string::npos : end - start);
            while (!why.empty() && why.front() == ' ')
            {
                why.erase(why.begin());
            }
            error = "the board could not send its frame: " + why;
            return false;
        }
        error = "the board did not answer. Its firmware may be older than the screen capture (flash it again), "
                "or it is not running";
        return false;
    }

    std::istringstream lines(received.substr(begin));
    std::string line;
    std::getline(lines, line);
    {
        std::istringstream header(line.substr(std::strlen(kBegin)));
        size_t bytes = 0;
        if (!(header >> frame.width >> frame.height >> frame.format >> bytes) || frame.width <= 0 ||
            frame.height <= 0)
        {
            error = "the board's answer starts with a header that cannot be read: " + line;
            return false;
        }
        const size_t pixelBytes = BytesPerPixel(frame.format);
        if (pixelBytes == 0)
        {
            error = "the board's framebuffer is " + frame.format + ", a format this cannot read";
            return false;
        }
        if (bytes != pixelBytes * static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height))
        {
            error = "the board's answer gives " + std::to_string(bytes) + " bytes for a " +
                    std::to_string(frame.width) + "x" + std::to_string(frame.height) + " " + frame.format + " frame";
            return false;
        }

        std::vector<uint8_t> data;
        data.reserve(bytes);
        bool ended = false;
        uint32_t expectedCrc = 0;
        // A board marks each line of the frame with a '~', and what comes
        // between without one is a log line. Older firmware marks none: all
        // its lines are the frame's.
        bool marked = false;
        const bool numbered = IsNumbered(received, begin);
        if (numbered)
        {
            // Numbered lines, each in its place, and the end line of the
            // last round of lines sent again.
            std::vector<bool> have;
            CollectNumberedLines(received, LineEnd(received, begin) + 1, bytes, data, have);
            for (size_t end = received.find(kEnd, begin); end != std::string::npos; end = received.find(kEnd, end + 1))
            {
                if (LineEnd(received, end) != std::string::npos)
                {
                    expectedCrc = static_cast<uint32_t>(
                        std::strtoul(received.c_str() + end + std::strlen(kEnd), nullptr, 16));
                    ended = true;
                }
            }
            const size_t missing = static_cast<size_t>(std::count(have.begin(), have.end(), false));
            if (!ended)
            {
                error = "the frame was cut short: " + std::to_string(have.size() - missing) + " of " +
                        std::to_string(have.size()) + " lines arrived";
                return false;
            }
            if (missing > 0)
            {
                error = "the frame was damaged in transit (" + std::to_string(missing) + " of " +
                        std::to_string(have.size()) +
                        " lines did not arrive whole, even asked for again); take it again";
                return false;
            }
        }
        while (!numbered && std::getline(lines, line))
        {
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }
            if (line.rfind(kEnd, 0) == 0)
            {
                expectedCrc = static_cast<uint32_t>(std::strtoul(line.c_str() + std::strlen(kEnd), nullptr, 16));
                ended = true;
                break;
            }
            if (!line.empty() && line.front() == '~')
            {
                marked = true;
                line.erase(line.begin());
            }
            else if (marked || line.empty())
            {
                continue;
            }
            if (!DecodeBase64Line(line, data))
            {
                error = "the frame data was broken in transit (a line that is not base64)";
                return false;
            }
        }
        if (!ended)
        {
            error = "the frame was cut short: " + std::to_string(data.size()) + " of " + std::to_string(bytes) +
                    " bytes arrived";
            return false;
        }
        if (data.size() != bytes || Crc32(data.data(), data.size()) != expectedCrc)
        {
            error = "the frame was damaged in transit (" + std::to_string(data.size()) + " of " +
                    std::to_string(bytes) + " bytes, CRC mismatch); take it again";
            return false;
        }

        const size_t pixels = static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height);
        frame.rgba.assign(pixels * 4, 255);
        // A board built with DEKI_RGB565_BIG_ENDIAN keeps RGB565 high byte
        // first and says so with _BE. RGB565A8 is the 565 value, then alpha.
        const bool is565 = frame.format.rfind("RGB565", 0) == 0;
        const bool bigEndian = frame.format.size() > 3 && frame.format.compare(frame.format.size() - 3, 3, "_BE") == 0;
        for (size_t i = 0; i < pixels; ++i)
        {
            uint8_t* px = &frame.rgba[i * 4];
            if (is565)
            {
                const uint8_t* p = &data[i * pixelBytes];
                const uint16_t v = bigEndian ? static_cast<uint16_t>((p[0] << 8) | p[1])
                                             : static_cast<uint16_t>(p[0] | (p[1] << 8));
                px[0] = static_cast<uint8_t>(((v >> 11) & 31) * 255 / 31);
                px[1] = static_cast<uint8_t>(((v >> 5) & 63) * 255 / 63);
                px[2] = static_cast<uint8_t>((v & 31) * 255 / 31);
            }
            else if (frame.format == "RGB888")
            {
                px[0] = data[i * 3];
                px[1] = data[i * 3 + 1];
                px[2] = data[i * 3 + 2];
            }
            else  // ARGB8888, a little-endian 0xAARRGGBB word: B G R A in memory
            {
                px[0] = data[i * 4 + 2];
                px[1] = data[i * 4 + 1];
                px[2] = data[i * 4];
            }
        }
    }
    return true;
}


bool CaptureDeviceScreenshot(const std::string& port, int timeoutMs, DeviceFrame& frame, std::string& error)
{
    // The answer is done at its end line, or an error's. A numbered one is
    // not while lines are missing: those are asked for again, a few at a
    // time, and the board sends them and the end line again. What came is
    // looked at from where the last look stopped, whole lines only: a frame
    // is megabytes.
    constexpr size_t kAskedAtOnce = 16;
    constexpr int kMostAsks = 64;
    constexpr auto kAnswerWait = std::chrono::seconds(2);
    size_t looked = 0;
    bool finished = false;
    int asks = 0;
    int unanswered = 0;
    bool waiting = false;
    auto askedAt = std::chrono::steady_clock::now();
    auto ask = [&](const std::string& text) -> std::string
    {
        const std::vector<size_t> missing = MissingScreenshotLines(text);
        if (missing.empty() || asks >= kMostAsks)
        {
            finished = true;
            return "\nDEKI:SCREENSHOT:DONE\n";
        }
        std::string again = "\nDEKI:SCREENSHOT:AGAIN";
        for (size_t i = 0; i < missing.size() && i < kAskedAtOnce; ++i)
        {
            again += " " + std::to_string(missing[i]);
        }
        ++asks;
        waiting = true;
        askedAt = std::chrono::steady_clock::now();
        return again + "\n";
    };
    auto replyFor = [&](const std::string& text) -> std::string
    {
        if (finished)
        {
            return {};
        }
        const size_t whole = text.rfind('\n');
        const size_t from = looked;
        if (whole != std::string::npos && whole >= from)
        {
            looked = whole + 1;
            const size_t failed = text.find(kError, from);
            if (failed != std::string::npos && failed < whole)
            {
                finished = true;
                return {};
            }
            const size_t end = text.find(kEnd, from);
            if (end != std::string::npos && end < whole)
            {
                waiting = false;
                unanswered = 0;
                if (!IsNumbered(text, text.rfind(kBegin)))
                {
                    finished = true;
                    return {};
                }
                return ask(text);
            }
        }
        // An ask the board did not hear (a character of it lost too) is made
        // again; one it never answers ends it, damaged.
        if (waiting && std::chrono::steady_clock::now() - askedAt > kAnswerWait)
        {
            if (++unanswered >= 3)
            {
                finished = true;
                return "\nDEKI:SCREENSHOT:DONE\n";
            }
            return ask(text);
        }
        return {};
    };
    auto done = [&](const std::string&) { return finished; };
    // The board says when it moves to the fast rate; this end follows.
    bool moved = false;
    size_t rateLooked = 0;
    auto rateFor = [&](const std::string& text) -> unsigned
    {
        if (moved)
        {
            return 0;
        }
        const size_t from = rateLooked > 32 ? rateLooked - 32 : 0;
        rateLooked = text.size();
        const size_t at = text.find(kBaud, from);
        if (at == std::string::npos)
        {
            return 0;
        }
        const size_t eol = text.find('\n', at);
        if (eol == std::string::npos)
        {
            // look again once the line is whole
            rateLooked = at;
            return 0;
        }
        moved = true;
        return static_cast<unsigned>(std::strtoul(text.c_str() + at + std::strlen(kBaud), nullptr, 10));
    };
    std::string received;
    const std::string request = "\nDEKI:SCREENSHOT " + std::to_string(kFastBaud) + " numbered\n";
    if (!SerialExchange(port, request, done, timeoutMs, received, error, rateFor, replyFor))
    {
        return false;
    }
    if (!finished && received.find(kBegin) == std::string::npos)
    {
        // Firmware from before a rate could be asked for does not know the
        // line with one: the bare line, at the rate the console has.
        looked = 0;
        received.clear();
        if (!SerialExchange(port, "\nDEKI:SCREENSHOT\n", done, timeoutMs, received, error, {}, replyFor))
        {
            return false;
        }
    }
    if (!finished && received.find(kBegin) == std::string::npos)
    {
        error = "no answer from the board on " + port + " within " + std::to_string(timeoutMs / 1000) +
                " s. Its firmware may be older than the screen capture (flash it again), or it is not running";
        return false;
    }
    return ParseDeviceScreenshot(received, frame, error);
}

bool ParseDeviceStats(const std::string& received, std::map<std::string, std::string>& stats, std::string& error)
{
    static const std::string kStats = "DEKI:STATS ";
    static const std::string kStatsError = "DEKI:STATS:ERROR";
    const size_t at = received.rfind(kStats);
    if (at == std::string::npos)
    {
        const size_t failed = received.rfind(kStatsError);
        if (failed != std::string::npos)
        {
            const size_t start = failed + kStatsError.size();
            const size_t end = received.find_first_of("\r\n", start);
            error = "the board has no statistics yet:" +
                    received.substr(start, end == std::string::npos ? std::string::npos : end - start);
        }
        else
        {
            error = "the board did not answer. Its firmware may be older than the statistics (flash it again), or "
                    "it is not running";
        }
        return false;
    }
    const size_t end = received.find_first_of("\r\n", at);
    if (end == std::string::npos)
    {
        error = "the board's statistics were cut short";
        return false;
    }
    std::istringstream fields(received.substr(at + kStats.size(), end - at - kStats.size()));
    std::string field;
    while (fields >> field)
    {
        const size_t eq = field.find('=');
        if (eq != std::string::npos)
        {
            stats[field.substr(0, eq)] = field.substr(eq + 1);
        }
    }
    return true;
}

bool QueryDeviceStats(const std::string& port, int timeoutMs, std::map<std::string, std::string>& stats,
                      std::string& error)
{
    std::string received;
    auto finished = [](const std::string& text)
    {
        const size_t at = text.rfind("DEKI:STATS");
        return at != std::string::npos && text.find('\n', at) != std::string::npos;
    };
    if (!SerialExchange(port, "\nDEKI:STATS\n", finished, timeoutMs, received, error))
    {
        return false;
    }
    return ParseDeviceStats(received, stats, error);
}

bool QueryDeviceMemory(const std::string& port, int timeoutMs, MemoryReport& report, std::string& error)
{
    std::string received;
    auto finished = [](const std::string& text)
    {
        const size_t at = text.rfind("DEKI:MEMORY:END");
        return at != std::string::npos && text.find('\n', at) != std::string::npos;
    };
    if (!SerialExchange(port, "\nDEKI:MEMORY\n", finished, timeoutMs, received, error))
    {
        return false;
    }
    return ParseMemoryReport(received, report, error);
}

std::string TouchRequest(const DeviceTouch& touch)
{
    std::ostringstream line;
    line << "\nDEKI:TOUCH " << touch.x << ' ' << touch.y << ' ' << touch.toX << ' ' << touch.toY << ' ' << touch.ms
         << ' ' << touch.times << '\n';
    return line.str();
}

bool ParseTouchAnswer(const std::string& received, int& lastsMs, std::string& error)
{
    static const std::string kOk = "DEKI:TOUCH:OK ";
    static const std::string kError = "DEKI:TOUCH:ERROR ";
    if (const size_t at = received.rfind(kOk); at != std::string::npos)
    {
        lastsMs = std::atoi(received.c_str() + at + kOk.size());
        return true;
    }
    if (const size_t at = received.rfind(kError); at != std::string::npos)
    {
        const size_t start = at + kError.size();
        error = "the board could not: " + received.substr(start, received.find_first_of("\r\n", start) - start);
        return false;
    }
    error = "the board did not answer. Its firmware may be older than touches from the editor (flash it again), or it "
            "is not running";
    return false;
}

bool TouchDevice(const std::string& port, int timeoutMs, const DeviceTouch& touch, int& lastsMs, std::string& error)
{
    std::string received;
    auto finished = [](const std::string& text)
    {
        const size_t at = text.rfind("DEKI:TOUCH:");
        return at != std::string::npos && text.find('\n', at) != std::string::npos;
    };
    if (!SerialExchange(port, TouchRequest(touch), finished, timeoutMs, received, error))
    {
        return false;
    }
    return ParseTouchAnswer(received, lastsMs, error);
}

}  // namespace DekiEditor
