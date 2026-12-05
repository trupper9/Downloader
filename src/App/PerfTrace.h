#ifndef DOWNLOADER_APP_PERF_TRACE_H
#define DOWNLOADER_APP_PERF_TRACE_H

#include <chrono>
#include <memory>
#include <string>

namespace Downloader {

// Stopwatch for window openings. It only writes (to %LOCALAPPDATA%\Downloader\perf.log) when the
// environment variable DOWNLOADER_PERF=1 is set; otherwise it costs nothing.
class PerfTrace {
public:
    using Clock = std::chrono::steady_clock;

    PerfTrace(std::wstring name, Clock::time_point start);
    void mark(const wchar_t* stage);

    static std::shared_ptr<PerfTrace> start(const wchar_t* name);  // nullptr when off
    // Starts counting from the moment the process was created (includes the runtime start).
    static std::shared_ptr<PerfTrace> startAtProcessCreation(const wchar_t* name);

private:
    std::wstring m_name;
    Clock::time_point m_start;
    Clock::time_point m_last;
};

// Marks a step if the stopwatch exists (a shortcut so `if` is not spread over the code).
void perfMark(const std::shared_ptr<PerfTrace>& trace, const wchar_t* stage);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_PERF_TRACE_H
