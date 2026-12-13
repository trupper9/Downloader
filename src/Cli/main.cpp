// dl.exe - uses the engine straight from the terminal. It is the test bench of Core.
//   dl <url> [-o folder] [-n name] [-c connections] [-l KB/s] [-m hls|dash|site] [-Q quality] [-q]
// Ctrl+C pauses and saves the state; running the same command again resumes.

#include <windows.h>

#include <shellapi.h>

#include "Download.h"
#include "Localization.h"
#include "Media.h"
#include "Text.h"

#pragma comment(lib, "shell32.lib")

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <fcntl.h>
#include <io.h>

namespace {

constexpr int EXIT_COMPLETED = 0;
constexpr int EXIT_FAILED = 1;
constexpr int EXIT_PAUSED = 2;
constexpr int EXIT_USAGE = 64;
constexpr uint64_t BYTES_PER_KILOBYTE = 1024;
constexpr double PERCENT = 100.0;
constexpr std::wstring_view USER_AGENT = L"Downloader/0.1";
constexpr std::chrono::milliseconds WAIT_STEP{100};

struct CliOptions
{
    dl::DownloadRequest request;
    uint64_t limitKilobytes = 0;
    bool quiet = false;
};

using OptionHandler = std::function<bool(CliOptions&, const std::wstring&)>;

const std::map<std::wstring, OptionHandler>& optionHandlers()
{
    static const std::map<std::wstring, OptionHandler> handlers = {
        {L"-o",
         [](CliOptions& options, const std::wstring& value) {
             options.request.directory = value;
             return true;
         }},
        {L"-n",
         [](CliOptions& options, const std::wstring& value) {
             options.request.fileName = value;
             return true;
         }},
        {L"-c",
         [](CliOptions& options, const std::wstring& value) {
             const std::optional<uint64_t> count = dl::parseUnsigned(value);
             options.request.maxConnections = static_cast<int>(count.value_or(0));

             return count.has_value();
         }},
        // Extra header ("Cookie: a=1"), as the browser sends through the app.
        {L"-H",
         [](CliOptions& options, const std::wstring& value) {
             options.request.headers.push_back(value);
             return value.find(L':') != std::wstring::npos;
         }},
        // Video: the link is a stream list (hls, dash) or a page for yt-dlp (site).
        {L"-m",
         [](CliOptions& options, const std::wstring& value) {
             const std::optional<dl::MediaKind> media = dl::mediaFromKey(value);
             options.request.media = media.value_or(dl::MediaKind::File);

             return media.has_value();
         }},
        {L"-Q",
         [](CliOptions& options, const std::wstring& value) {
             options.request.quality = value;
             return true;
         }},
        {L"-l",
         [](CliOptions& options, const std::wstring& value) {
             const std::optional<uint64_t> limit = dl::parseUnsigned(value);
             options.limitKilobytes = limit.value_or(0);

             return limit.has_value();
         }},
    };

    return handlers;
}

// The command line split like the shell does, without the program name.
std::vector<std::wstring> commandLineArguments()
{
    int count = 0;
    LPWSTR* raw = CommandLineToArgvW(GetCommandLineW(), &count);

    if (raw == nullptr) {
        return {};
    }

    const std::span<LPWSTR> all(raw, static_cast<size_t>(count));
    std::vector<std::wstring> arguments;

    if (count > 1) {
        arguments.assign(all.begin() + 1, all.end());
    }

    LocalFree(static_cast<HLOCAL>(raw));

    return arguments;
}

// Applies "-x value"; returns how many arguments were used, or nothing when the option is wrong.
std::optional<size_t> applyOption(CliOptions& options, const std::vector<std::wstring>& arguments, size_t index)
{
    const std::wstring& argument = arguments.at(index);

    if (argument == L"-q") {
        options.quiet = true;
        return 1;
    }

    const auto handler = optionHandlers().find(argument);

    if (handler == optionHandlers().end()) {
        options.request.url = argument;
        return 1;
    }

    const bool hasValue = index + 1 < arguments.size();

    if (!hasValue || !handler->second(options, arguments.at(index + 1))) {
        return std::nullopt;
    }

    return 2;
}

std::optional<CliOptions> parseArguments(const std::vector<std::wstring>& arguments)
{
    CliOptions options;
    options.request.directory = std::filesystem::current_path().wstring();
    size_t index = 0;

    while (index < arguments.size()) {
        const std::optional<size_t> used = applyOption(options, arguments, index);

        if (!used) {
            return std::nullopt;
        }

        index += *used;
    }

    if (options.request.url.empty()) {
        return std::nullopt;
    }

    if (options.request.media != dl::MediaKind::File && options.request.fileName.empty()) {
        options.request.fileName = std::wstring(dl::DEFAULT_VIDEO_NAME);
    }

    return options;
}

std::atomic<bool>& interrupted()
{
    static std::atomic<bool> flag{false};
    return flag;
}

BOOL WINAPI onConsoleSignal(DWORD signal)
{
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) {
        return FALSE;
    }

    interrupted() = true;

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

    const double percent =
        PERCENT * static_cast<double>(progress.receivedBytes) / static_cast<double>(*progress.totalBytes);

    return std::format(L"{:<11} {:5.1f}%  {} {} {}  {}/s  {}  {}", dl::statusLabel(progress.status), percent, received,
                       dl::tr("cli.of"), dl::formatBytes(*progress.totalBytes), speed,
                       dl::trf("cli.connections", progress.connections),
                       dl::trf("cli.segments", progress.segments.size()));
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

void printError(const std::wstring& text)
{
    std::wcerr << text << L'\n';
}

dl::DownloadTuning tuningFor(const CliOptions& options)
{
    dl::DownloadTuning tuning;
    tuning.session = std::make_shared<const dl::HttpSession>(std::wstring(USER_AGENT));
    tuning.maxConnections = options.request.maxConnections;
    tuning.retryDelay = std::chrono::seconds(1);

    return tuning;
}

// Runs the download until it finishes, fails or pauses (Ctrl+C) and returns how it ended.
dl::DownloadProgress runDownload(const CliOptions& options)
{
    dl::RateLimiter limiter;
    limiter.setLimit(options.limitKilobytes * BYTES_PER_KILOBYTE);
    std::mutex mutex;
    std::condition_variable finished;
    std::optional<dl::DownloadProgress> last;
    const bool quiet = options.quiet;

    dl::Download download(limiter, options.request, [&](const dl::DownloadProgress& progress) {
        if (!quiet) {
            std::wprintf(L"\r%-100s", describe(progress).c_str());
        }

        const std::scoped_lock lock(mutex);
        last = progress;
        finished.notify_all();
    });

    download.setTuning(tuningFor(options));
    download.start();
    std::unique_lock lock(mutex);

    while (!last || !isFinal(last->status) || download.isRunning()) {
        finished.wait_for(lock, WAIT_STEP);

        if (interrupted().exchange(false)) {
            download.pause();
        }
    }

    return *last;
}

int run()
{
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);

    // UTF-8 output both on the console and when redirected to a file/pipe.
    _setmode(_fileno(stdout), _O_U8TEXT);
    _setmode(_fileno(stderr), _O_U8TEXT);
    const std::optional<CliOptions> options = parseArguments(commandLineArguments());

    if (!options) {
        printError(dl::tr("cli.usage"));
        return EXIT_USAGE;
    }

    SetConsoleCtrlHandler(onConsoleSignal, TRUE);
    const dl::DownloadProgress result = runDownload(*options);
    std::wprintf(L"\r%-100s\n", describe(result).c_str());

    if (!result.error.empty() && result.status != dl::DownloadStatus::Completed) {
        printError(dl::trf("cli.error", result.error));
    }

    if (result.status == dl::DownloadStatus::Completed) {
        std::wprintf(L"%s\n", dl::trf("cli.saved", result.filePath).c_str());
    }

    return exitCodeFor(result.status);
}

} // namespace

int main()
{
    try {
        return run();
    } catch (const std::exception& error) {
        // C output here: a stream could throw again while reporting the first error.
        [[maybe_unused]] const int written = std::fprintf(stderr, "%s\n", error.what());

        return EXIT_FAILED;
    } catch (...) {
        return EXIT_FAILED;
    }
}
