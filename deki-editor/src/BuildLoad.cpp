#include <deki-editor/BuildLoad.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/resource.h>
#endif

namespace DekiEditor
{

namespace
{

// What one compile job may take: a heavy editor file peaks at about 1.2 GB.
constexpr uint64_t kMemoryPerJob = 1536ull * 1024 * 1024;
// The same for a firmware build by ESP-IDF, whose sources are small: in a whole
// build for an ESP32-P4 half of them stayed below 50 MB, and the largest took
// 700 MB. With the editor's figure a computer with 5 GB free compiled two
// files at a time, and left most of the processor and the memory unused.
constexpr uint64_t kMemoryPerIdfJob = 768ull * 1024 * 1024;
// Left free for everything else running, and the linker that follows.
constexpr uint64_t kMemoryReserve = 2048ull * 1024 * 1024;

// The two variables, what one job may take in the builds that read each, and
// whether the user had set it before the first build.
struct JobVariable
{
    const char* name;
    uint64_t memoryPerJob;
    bool userSet;
};

// Read once, at the first build. Nothing in the editor writes these on
// macOS or Linux, so a later read would see the same.
const JobVariable* JobVariables()
{
    static const JobVariable s_Variables[] = {
        { "CMAKE_BUILD_PARALLEL_LEVEL", kMemoryPerJob, std::getenv("CMAKE_BUILD_PARALLEL_LEVEL") != nullptr },
        { "IDF_PY_BUILD_JOBS", kMemoryPerIdfJob, std::getenv("IDF_PY_BUILD_JOBS") != nullptr },
        { nullptr, 0, false },
    };
    return s_Variables;
}

// Physical memory free to use now, or 0 when it cannot be read.
uint64_t AvailableMemory()
{
#ifdef _WIN32
    MEMORYSTATUSEX status = {};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? status.ullAvailPhys : 0;
#elif defined(__linux__)
    std::ifstream meminfo("/proc/meminfo");
    std::string key;
    uint64_t kb = 0;
    std::string unit;
    while (meminfo >> key >> kb >> unit)
    {
        if (key == "MemAvailable:")
        {
            return kb * 1024;
        }
    }
    return 0;
#else
    return 0;  // macOS: no cheap figure that means "free to use"; cores alone decide
#endif
}

int JobsWithFreeMemory(uint64_t memoryPerJob)
{
    const int cores = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
    return BuildJobsFor(AvailableMemory(), memoryPerJob, cores);
}

}  // namespace

unsigned long BuildPriorityFlag()
{
#ifdef _WIN32
    return BELOW_NORMAL_PRIORITY_CLASS;
#else
    return 0;
#endif
}

void LowerBuildPriority()
{
#ifndef _WIN32
    setpriority(PRIO_PROCESS, 0, 10);
#endif
}

std::string AtBuildPriority(const std::string& shellLine)
{
#ifdef _WIN32
    return shellLine;
#else
    std::string quoted;
    for (char c : shellLine)
    {
        if (c == '\'')
        {
            quoted += "'\\''";
        }
        else
        {
            quoted += c;
        }
    }
    return "nice -n 10 /bin/sh -c '" + WithBuildJobs(quoted) + "'";
#endif
}

int BuildJobsFor(uint64_t availableMemory, uint64_t memoryPerJob, int cores)
{
    if (availableMemory == 0)
    {
        return cores;
    }
    const uint64_t spare = availableMemory > kMemoryReserve ? availableMemory - kMemoryReserve : 0;
    const int byMemory = static_cast<int>(std::min<uint64_t>(spare / memoryPerJob, 1024));
    return std::clamp(byMemory, 1, cores);
}

int BuildJobCount()
{
    return JobsWithFreeMemory(kMemoryPerJob);
}

void PrepareBuildJobs()
{
#ifdef _WIN32
    // The Win32 environment is what CreateProcess passes on, and Windows
    // locks it for each read and write.
    static std::mutex s_Mutex;
    std::lock_guard<std::mutex> lock(s_Mutex);
    for (const JobVariable* variable = JobVariables(); variable->name; ++variable)
    {
        if (!variable->userSet)
        {
            const std::string jobs = std::to_string(JobsWithFreeMemory(variable->memoryPerJob));
            SetEnvironmentVariableA(variable->name, jobs.c_str());
        }
    }
#endif
}

std::string WithBuildJobs(const std::string& shellLine)
{
#ifdef _WIN32
    return shellLine;
#else
    std::string exports;
    for (const JobVariable* variable = JobVariables(); variable->name; ++variable)
    {
        if (!variable->userSet)
        {
            exports +=
                std::string(" ") + variable->name + "=" + std::to_string(JobsWithFreeMemory(variable->memoryPerJob));
        }
    }
    return exports.empty() ? shellLine : "export" + exports + "; " + shellLine;
#endif
}

}  // namespace DekiEditor
