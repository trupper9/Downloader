// UnitTests.exe --live-connections <url> <folder>
//
// Changes the connection limit of a real running download and reports, for each phase, the most
// connections that were open. tests/engine_tests.py runs it against the slow local server and checks
// the numbers and the downloaded file.

#include "LiveConnections.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

#include "Download.h"
#include "Http.h"
#include "RateLimiter.h"

namespace test {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int START_CONNECTIONS = 8;
constexpr int LOWERED_CONNECTIONS = 2;
constexpr int RAISED_CONNECTIONS = 6;
constexpr auto SAMPLE_STEP = std::chrono::milliseconds(50);
constexpr auto START_TIMEOUT = std::chrono::seconds(15);
// Time for the extra connections to leave, or for the new ones to start (one monitor tick and a request).
constexpr auto SETTLE_TIME = std::chrono::milliseconds(1500);
constexpr auto MEASURE_TIME = std::chrono::milliseconds(1500);
constexpr auto FINISH_TIMEOUT = std::chrono::seconds(120);

// Most connections open during `duration`, or until `enough` is reached.
int peakConnections(const dl::Download& download, Clock::duration duration, int enough)
{
    const auto deadline = Clock::now() + duration;
    int peak = 0;

    while (Clock::now() < deadline && peak < enough) {
        peak = std::max(peak, download.progress().connections);
        std::this_thread::sleep_for(SAMPLE_STEP);
    }

    return peak;
}

bool waitUntilFinished(const dl::Download& download)
{
    const auto deadline = Clock::now() + FINISH_TIMEOUT;

    while (Clock::now() < deadline) {
        if (!download.isRunning()) {
            return true;
        }

        std::this_thread::sleep_for(SAMPLE_STEP);
    }

    return false;
}

} // namespace

int runLiveConnections(const std::wstring& url, const std::wstring& directory)
{
    dl::RateLimiter limiter;
    dl::Download download(limiter, dl::DownloadRequest{.url = url, .directory = directory, .fileName = L"live.bin"},
                          [](const dl::DownloadProgress&) {});
    dl::DownloadTuning tuning;
    tuning.session = std::make_shared<const dl::HttpSession>(L"Downloader-tests");
    tuning.maxConnections = START_CONNECTIONS;
    download.setTuning(tuning);
    download.start();

    const int started = peakConnections(download, START_TIMEOUT, START_CONNECTIONS);
    download.setConnectionLimit(LOWERED_CONNECTIONS);
    std::this_thread::sleep_for(SETTLE_TIME);
    const int lowered = peakConnections(download, MEASURE_TIME, START_CONNECTIONS);
    download.setConnectionLimit(RAISED_CONNECTIONS);
    std::this_thread::sleep_for(SETTLE_TIME);
    const int raised = peakConnections(download, MEASURE_TIME, RAISED_CONNECTIONS);
    const bool finished = waitUntilFinished(download);
    const dl::DownloadProgress last = download.progress();

    std::printf("started %d\nlowered %d\nraised %d\nfinished %d\nstatus %ls\n", started, lowered, raised,
                static_cast<int>(finished), dl::statusKey(last.status).c_str());

    if (!finished || last.status != dl::DownloadStatus::Completed) {
        return 1;
    }

    return 0;
}

} // namespace test
