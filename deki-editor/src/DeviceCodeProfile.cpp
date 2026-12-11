#include <deki-editor/DeviceCodeProfile.h>
#include <deki-editor/SerialPorts.h>
#include <deki-editor/ShellCommand.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace DekiEditor
{

namespace
{

// "name=value" on a line of space-separated pairs; 0 when it is not there.
int NumberOf(const std::string& line, const char* name)
{
    const std::string key = std::string(" ") + name + "=";
    const size_t at = line.find(key);
    return at == std::string::npos ? 0 : std::atoi(line.c_str() + at + key.size());
}

// A function's name without its arguments: "QuadBlit::Blit(Source const&)"
// is "QuadBlit::Blit". A template's arguments stay: they tell two kernels
// apart. (A template is named with what it returns in front; "void" there
// says nothing.)
std::string ShortName(const std::string& full)
{
    const std::string name = full.compare(0, 5, "void ") == 0 ? full.substr(5) : full;
    int depth = 0;
    for (size_t i = 0; i < name.size(); ++i)
    {
        const char c = name[i];
        if (c == '<')
        {
            ++depth;
        }
        else if (c == '>')
        {
            --depth;
        }
        else if (c == '(' && depth == 0)
        {
            if (name.compare(i, 21, "(anonymous namespace)") == 0)
            {
                i += 20;
                continue;
            }
            return name.substr(0, i);
        }
    }
    return name;
}

// The C library's copying and filling, which say nothing without who asked.
bool IsLibraryLeaf(const std::string& name)
{
    static const char* const kLeafs[] = { "memcpy", "memset", "memmove", "memcmp", "strlen", "strcmp" };
    for (const char* leaf : kLeafs)
    {
        if (name == leaf)
        {
            return true;
        }
    }
    return false;
}

// The function an address is in, not one inlined there: the last name.
std::string OuterName(const DeviceCodeNames& names, uint32_t address)
{
    const auto it = names.find(address);
    if (it == names.end() || it->second.empty() || it->second.back() == "??")
    {
        return std::string();
    }
    return ShortName(it->second.back());
}

std::string Quoted(const std::string& path)
{
    return "\"" + path + "\"";
}

}

bool ParseDeviceCodeSamples(const std::string& received, DeviceCodeSamples& samples, std::string& error)
{
    samples = DeviceCodeSamples{};
    const size_t refused = received.rfind("DEKI:SAMPLES:ERROR");
    if (refused != std::string::npos)
    {
        const size_t end = received.find_first_of("\r\n", refused);
        error = "the board could not sample: " + received.substr(refused + 19, end - refused - 19);
        return false;
    }
    const size_t start = received.rfind("DEKI:SAMPLES kept=");
    if (start == std::string::npos)
    {
        error = "no samples came back (the board's firmware may be older than DEKI:SAMPLE: build and flash the game "
                "again)";
        return false;
    }
    if (received.find("DEKI:SAMPLES:END", start) == std::string::npos)
    {
        error = "the board's answer was cut short";
        return false;
    }
    std::istringstream lines(received.substr(start));
    std::string line;
    while (std::getline(lines, line))
    {
        if (line.compare(0, 13, "DEKI:SAMPLES ") == 0)
        {
            samples.kept = NumberOf(line, "kept");
            samples.total = NumberOf(line, "total");
            samples.slowFrames = NumberOf(line, "slowFrames");
            samples.frames = NumberOf(line, "frames");
            samples.periodUs = NumberOf(line, "periodUs");
        }
        else if (line.compare(0, 12, "DEKI:SAMPLE ") == 0)
        {
            DeviceCodeSample s;
            unsigned address = 0, returnsTo = 0, count = 0;
            if (std::sscanf(line.c_str() + 12, "%x %x %u", &address, &returnsTo, &count) == 3 && count > 0)
            {
                s.address = address;
                s.returnsTo = returnsTo;
                s.count = count;
                samples.samples.push_back(s);
            }
        }
        else if (line.compare(0, 16, "DEKI:SAMPLES:END") == 0)
        {
            break;
        }
    }
    return true;
}

bool QueryDeviceCodeSamples(const std::string& port, double slowerThanMs, DeviceCodeSamples& samples,
                            std::string& error)
{
    const std::string request =
        "\nDEKI:SAMPLE " + std::to_string(static_cast<long long>(slowerThanMs * 1000.0)) + "\n";
    std::string received;
    auto finished = [](const std::string& text)
    {
        const size_t at = text.rfind("DEKI:SAMPLES:END");
        const size_t refused = text.rfind("DEKI:SAMPLES:ERROR");
        return (at != std::string::npos && text.find('\n', at) != std::string::npos) ||
               (refused != std::string::npos && text.find('\n', refused) != std::string::npos);
    };
    // Twelve seconds of sampling, then the answer at the console's speed.
    if (!SerialExchange(port, request, finished, 75000, received, error))
    {
        return false;
    }
    return ParseDeviceCodeSamples(received, samples, error);
}

void ParseAddr2Line(const std::string& output, DeviceCodeNames& names)
{
    std::istringstream lines(output);
    std::string line;
    std::vector<std::string>* current = nullptr;
    bool functionNext = true;
    while (std::getline(lines, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        if (line.compare(0, 2, "0x") == 0 && line.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos)
        {
            current = &names[static_cast<uint32_t>(std::strtoul(line.c_str() + 2, nullptr, 16))];
            current->clear();
            functionNext = true;
            continue;
        }
        if (!current)
        {
            continue;
        }
        // A function's line, then its file's, in turns.
        if (functionNext)
        {
            current->push_back(line);
        }
        functionNext = !functionNext;
    }
}

bool FindCodeNamer(const std::string& buildDirectory, std::string& addr2line, std::string& firmware,
                   std::string& error)
{
    namespace fs = std::filesystem;
    addr2line.clear();
    firmware.clear();
    std::error_code ec;
    if (!fs::is_directory(buildDirectory, ec))
    {
        error = "nothing is built yet in " + buildDirectory + ": build the game for the board first";
        return false;
    }
    // The newest firmware with its symbols, beside the cache of the build
    // that made it. A bootloader's is not the game.
    fs::path found;
    fs::file_time_type foundAt{};
    for (fs::recursive_directory_iterator it(buildDirectory, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
    {
        if (it.depth() > 2)
        {
            it.disable_recursion_pending();
            continue;
        }
        const fs::path& p = it->path();
        if (it->is_directory(ec))
        {
            const std::string name = p.filename().string();
            if (name == "bootloader" || name == "CMakeFiles" || name == "managed_components" || name == "esp-idf")
            {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (p.extension() != ".elf" || !fs::exists(p.parent_path() / "CMakeCache.txt", ec))
        {
            continue;
        }
        const fs::file_time_type at = fs::last_write_time(p, ec);
        if (found.empty() || at > foundAt)
        {
            found = p;
            foundAt = at;
        }
    }
    if (found.empty())
    {
        error = "no firmware with its function names (.elf) in " + buildDirectory + ": build the game for the board "
                "first";
        return false;
    }
    firmware = found.generic_string();

    // CMake notes the toolchain's addr2line itself; failing that, it is
    // beside the compiler under the same prefix
    // (riscv32-esp-elf-g++.exe -> riscv32-esp-elf-addr2line.exe).
    std::ifstream cache(found.parent_path() / "CMakeCache.txt");
    std::string line, compiler, noted;
    auto valueOf = [](const std::string& entry)
    {
        const size_t eq = entry.find('=');
        std::string value = eq == std::string::npos ? std::string() : entry.substr(eq + 1);
        while (!value.empty() && (value.back() == '\r' || value.back() == ' '))
        {
            value.pop_back();
        }
        return value;
    };
    while (std::getline(cache, line))
    {
        if (line.compare(0, 16, "CMAKE_ADDR2LINE:") == 0)
        {
            noted = valueOf(line);
        }
        else if (line.compare(0, 19, "CMAKE_CXX_COMPILER:") == 0 ||
                 (compiler.empty() && line.compare(0, 17, "CMAKE_C_COMPILER:") == 0))
        {
            compiler = valueOf(line);
        }
    }
    fs::path tool(noted);
    if (noted.empty() || !fs::exists(tool, ec))
    {
        const fs::path compilerPath(compiler);
        const std::string stem = compilerPath.stem().string();
        const size_t dash = stem.find_last_of('-');
        const std::string prefix = dash == std::string::npos ? std::string() : stem.substr(0, dash + 1);
        tool = compilerPath.parent_path() / (prefix + "addr2line" + compilerPath.extension().string());
        if (compiler.empty() || !fs::exists(tool, ec))
        {
            error = "the compiler that built " + firmware + " has no addr2line beside it to name its functions";
            return false;
        }
    }
    addr2line = tool.generic_string();
    return true;
}

bool NameDeviceCode(const std::string& addr2line, const std::string& firmware, const DeviceCodeSamples& samples,
                    DeviceCodeNames& names, std::string& error)
{
    namespace fs = std::filesystem;
    std::set<uint32_t> addresses;
    for (const DeviceCodeSample& s : samples.samples)
    {
        addresses.insert(s.address);
        addresses.insert(s.returnsTo);
    }
    if (addresses.empty())
    {
        return true;
    }
    // The addresses in a file: too many for a command line.
    std::error_code ec;
    const fs::path list = fs::temp_directory_path(ec) / "deki-code-addresses.txt";
    {
        std::ofstream out(list);
        for (uint32_t a : addresses)
        {
            char text[16];
            std::snprintf(text, sizeof(text), "%x\n", static_cast<unsigned>(a));
            out << text;
        }
        if (!out)
        {
            error = "could not write " + list.string();
            return false;
        }
    }
    std::string output;
    const std::string command = Quoted(addr2line) + " -f -C -i -a -e " + Quoted(firmware) + " < " + Quoted(list.string());
    const int code = RunShellCommand(command, std::string(), [&output](const std::string& line) { output += line + "\n"; });
    fs::remove(list, ec);
    if (code != 0)
    {
        error = "addr2line could not read " + firmware;
        return false;
    }
    ParseAddr2Line(output, names);
    return true;
}

std::vector<DeviceCodeRow> SummariseDeviceCode(const DeviceCodeSamples& samples, const DeviceCodeNames& names)
{
    std::map<std::pair<std::string, std::string>, uint64_t> counts;
    uint64_t total = 0;
    for (const DeviceCodeSample& s : samples.samples)
    {
        std::string function = OuterName(names, s.address);
        std::string calledFrom;
        if (function.empty())
        {
            function = "(code without a name: the chip's own ROM, or another firmware)";
        }
        else if (IsLibraryLeaf(function))
        {
            calledFrom = OuterName(names, s.returnsTo);
        }
        counts[{ function, calledFrom }] += s.count;
        total += s.count;
    }
    std::vector<DeviceCodeRow> rows;
    rows.reserve(counts.size());
    const double frames = samples.slowFrames > 0 ? static_cast<double>(samples.slowFrames) : 1.0;
    for (const auto& [key, count] : counts)
    {
        DeviceCodeRow row;
        row.function = key.first;
        row.calledFrom = key.second;
        row.msPerFrame = static_cast<double>(count) * samples.periodUs / 1000.0 / frames;
        row.percent = total > 0 ? 100.0 * static_cast<double>(count) / static_cast<double>(total) : 0.0;
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(),
              [](const DeviceCodeRow& a, const DeviceCodeRow& b) { return a.msPerFrame > b.msPerFrame; });
    return rows;
}

}
