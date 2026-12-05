// dl.exe - uses the engine straight from the terminal. It is the test bench of Core.
//   dl <url> [-o folder] [-n name] [-c connections] [-l KB/s] [-q]
// Ctrl+C pauses and saves the state; running the same command again resumes.

#include "Download.h"
#include "Localization.h"
#include "Text.h"

#include <windows.h>

#include <fcntl.h>
#include <io.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace {

constexpr int EXIT_COMPLETED = 0;
constexpr int EXIT_FAILED = 1;
constexpr int EXIT_PAUSED = 2;
constexpr int EXIT_USAGE = 64;
constexpr uint64_t BYTES_PER_KILOBYTE = 1024;
constexpr double PERCENT = 100.0;
constexpr std::wstring_view USER_AGENT = L"Downloader/0.1";

struct CliOptions {
    dl::DownloadRequest request;
    uint64_t limitKilobytes = 0;
    bool quiet = false;
};

using OptionHandler = std::function<bool(CliOptions&, const std::wstring&)>;

const std::map<std::wstring, OptionHandler>& optionHandlers()
{
    static const std::map<std::wstring, OptionHandler> handlers = {
        {L"-o", [](CliOptions& options, const std::wstring& value) { options.request.directory = value; return true; }},
        {L"-n", [](CliOptions& options, const std::wstring& value) { options.request.fileName = value; return true; }},
        {L"-c", [](CliOptions& options, const std::wstring& value) {
             const std::optional<uint64_t> count = dl::parseUnsigned(value);
             options.request.maxConnections = static_cast<int>(count.value_or(0));

             return count.has_value();
         }},
        // Extra header ("Cookie: a=1"), as the browser sends through the app.
        {L"-H", [](CliOptions& options, const std::wstring& value) {
             options.request.headers.push_back(value);
             return value.find(L':') != std::wstring::npos;
         }},
        {L"-l", [](CliOptions& options, const std::wstring& value) {
             const std::optional<uint64_t> limit = dl::parseUnsigned(value);
             options.limitKilobytes = limit.value_or(0);

             return limit.has_value();
         }},
    };

    return handlers;
}

std::optional<CliOptions> parseArguments(int argc, wchar_t** argv)
{
    CliOptions options;
    options.request.directory = std::filesystem::current_path().wstring();

    for (int i = 1; i < argc; ++i) {
        const std::wstring argument = argv[i];

        if (argument == L"-q") {
            options.quiet = true;
            continue;
        }

        const auto handler = optionHandlers().find(argument);

        if (handler != optionHandlers().end()) {
            ++i;

            if (i >= argc || !handler->second(options, argv[i])) {
                return std::nullopt;
            }

            continue;
        }

        options.request.url = argument;
    }

    if (options.request.url.empty()) {
        return std::nullopt;
    }

    return options;
}

std::atomic<bool> g_interrupted{false};

BOOL WINAPI onConsoleSignal(DWORD signal)
{
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) {
        return FALSE;
    }

    g_interrupted = true;

    return TRUE;
}

std::wstring describe(const dl::DownloadProgress& progress)
{
    const std::wstring received = dl::formatBytes(progress.receivedBytes);
    const std::wstring speed = dl::formatBytes(static_cast<uint64_t>(progress.bytesPerSecond));

    if (!progress.totalBytes || *progress.totalBytes == 0) {
        return std::format(L"{:<11} {}  {}/s  {}", dl::statusLabel(progress.status), received, speed,
                           dl::trf("cli.connections", progress.connections));
    }

    const double percent = PERCENT * static_cast<double>(progress.receivedBytes) / static_cast<double>(*progress.totalBytes);

    return std::format(L"{:<11} {:5.1f}%  {} {} {}  {}/s  {}  {}", dl::statusLabel(progress.status), percent, received,
                       dl::tr("cli.of"), dl::formatBytes(*progress.totalBytes), speed,
                       dl::trf("cli.connections", progress.connections), dl::trf("cli.segments", progress.segments.size()));
}

bool isFinal(dl::DownloadStatus status)
{
    return status == dl::DownloadStatus::Completed || status == dl::DownloadStatus::Failed ||
           status == dl::DownloadStatus::Paused;
}

int exitCodeFor(dl::DownloadStatus status)
{
    if (status == dl::DownloadStatus::Completed) {
        return EXIT_COMPLETED;
    }

    if (status == dl::DownloadStatus::Paused) {
        return EXIT_PAUSED;
    }

    return EXIT_FAILED;
}

void printUsage()
{
    std::fwprintf(stderr, L"%s\n", dl::tr("cli.usage").c_str());
}

}  // namespace

int wmain(int argc, wchar_t** argv)
{
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);

    // UTF-8 output both on the console and when redirected to a file/pipe.
    _setmode(_fileno(stdout), _O_U8TEXT);
    _setmode(_fileno(stderr), _O_U8TEXT);
    const std::optional<CliOptions> options = parseArguments(argc, argv);

    if (!options) {
        printUsage();
        return EXIT_USAGE;
    }

    SetConsoleCtrlHandler(onConsoleSignal, TRUE);

    dl::DownloadTuning tuning;
    tuning.session = std::make_shared<const dl::HttpSession>(std::wstring(USER_AGENT));
    tuning.maxConnections = options->request.maxConnections;
    tuning.retryDelay = std::chrono::seconds(1);
    dl::RateLimiter limiter;
    limiter.setLimit(options->limitKilobytes * BYTES_PER_KILOBYTE);

    std::mutex mutex;
    std::condition_variable finished;
    std::optional<dl::DownloadProgress> last;
    const bool quiet = options->quiet;

    dl::Download download(limiter, options->request, [&](const dl::DownloadProgress& progress) {
        if (!quiet) {
            std::wprintf(L"\r%-100s", describe(progress).c_str());
        }

        const std::lock_guard lock(mutex);
        last = progress;
        finished.notify_all();
    });

    download.setTuning(tuning);
    download.start();

    std::unique_lock lock(mutex);

    while (!last || !isFinal(last->status) || download.isRunning()) {
        finished.wait_for(lock, std::chrono::milliseconds(100));

        if (g_interrupted.exchange(false)) {
            download.pause();
        }
    }

    const dl::DownloadProgress result = *last;
    lock.unlock();

    std::wprintf(L"\r%-100s\n", describe(result).c_str());

    if (!result.error.empty() && result.status != dl::DownloadStatus::Completed) {
        std::fwprintf(stderr, L"%s\n", dl::trf("cli.error", result.error).c_str());
    }

    if (result.status == dl::DownloadStatus::Completed) {
        std::wprintf(L"%s\n", dl::trf("cli.saved", result.filePath).c_str());
    }

    return exitCodeFor(result.status);
}
