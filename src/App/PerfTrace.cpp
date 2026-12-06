#include "pch.h"

#include "PerfTrace.h"

#include <cstdlib>
#include <format>
#include <fstream>
#include <mutex>

#include "Environment.h"
#include "PartFile.h"
#include "Paths.h"
#include "Text.h"

namespace Downloader {

namespace {

constexpr std::wstring_view ENABLE_VARIABLE = L"DOWNLOADER_PERF";
constexpr std::wstring_view LOG_FILE = L"perf.log";

bool tracingEnabled()
{
    static const bool enabled = dl::isEnvironmentSwitchOn(std::wstring(ENABLE_VARIABLE));
    return enabled;
}

void writeLine(const std::wstring& line)
{
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    std::ofstream file(dl::joinPath(dl::defaultDataDirectory(), std::wstring(LOG_FILE)),
                       std::ios::app | std::ios::binary);
    file << dl::toUtf8(line) << '\n';
}

double millisecondsBetween(std::chrono::steady_clock::time_point from, std::chrono::steady_clock::time_point to)
{
    return std::chrono::duration<double, std::milli>(to - from).count();
}

} // namespace

PerfTrace::PerfTrace(std::wstring name, Clock::time_point start)
    : m_name(std::move(name)), m_start(start), m_last(start)
{}

void PerfTrace::mark(const wchar_t* stage)
{
    const Clock::time_point now = Clock::now();
    writeLine(std::format(L"{:<10} {:<22} +{:7.1f} ms  total {:7.1f} ms", m_name, stage,
                          millisecondsBetween(m_last, now), millisecondsBetween(m_start, now)));
    m_last = now;
}

std::shared_ptr<PerfTrace> PerfTrace::start(const wchar_t* name)
{
    if (!tracingEnabled()) {
        return nullptr;
    }

    return std::make_shared<PerfTrace>(name, Clock::now());
}

std::shared_ptr<PerfTrace> PerfTrace::startAtProcessCreation(const wchar_t* name)
{
    if (!tracingEnabled()) {
        return nullptr;
    }

    FILETIME created{};
    FILETIME unused{};
    GetProcessTimes(GetCurrentProcess(), &created, &unused, &unused, &unused);
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    constexpr int DWORD_BITS = 32;
    const auto ticks = [](const FILETIME& time) {
        return (static_cast<uint64_t>(time.dwHighDateTime) << DWORD_BITS) | time.dwLowDateTime;
    };

    // FILETIME counts in units of 100 ns.
    constexpr uint64_t TICKS_PER_MICROSECOND = 10;
    const std::chrono::microseconds alive((ticks(now) - ticks(created)) / TICKS_PER_MICROSECOND);
    auto trace = std::make_shared<PerfTrace>(name, Clock::now() - alive);
    trace->mark(L"OnLaunched (runtime pronto)");

    return trace;
}

void perfMark(const std::shared_ptr<PerfTrace>& trace, const wchar_t* stage)
{
    if (trace) {
        trace->mark(stage);
    }
}

} // namespace Downloader
