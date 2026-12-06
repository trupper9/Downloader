// UnitTests.exe - Core tests (text, URLs, languages, segments, state, settings,
// secrets, mark of the web and the local channel). Exits with 1 if any fails.
// With --live-connections it runs the live connection limit check instead (LiveConnections.cpp).

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <format>
#include <span>
#include <string>
#include <vector>

#include <windows.h>

#include <crtdbg.h>
#include <fcntl.h>
#include <io.h>
#include <shellapi.h>

#include "Check.h"
#include "LiveConnections.h"
#include "Localization.h"
#include "Text.h"

#pragma comment(lib, "shell32.lib")

namespace test {

namespace {

struct Counters
{
    int failures = 0;
    int checks = 0;
    bool currentFailed = false;
};

Counters& counters()
{
    static Counters instance;
    return instance;
}

} // namespace

std::vector<Case>& registry()
{
    static std::vector<Case> cases;
    return cases;
}

// For error paths that must not throw again: C output instead of streams.
void printFailure(const char* text, const char* detail) noexcept
{
    [[maybe_unused]] const int written = std::fprintf(stderr, "%s%s\n", text, detail);
}

// Runs before main: if even registering a test fails (out of memory), stopping is all that is left.
Registrar::Registrar(const char* name, TestFunction run) noexcept
{
    try {
        registry().push_back(Case{.name = name, .run = run});
    } catch (...) {
        printFailure("could not register the tests", "");
        std::abort();
    }
}

void report(bool passed, const Location& where, const std::string& expression, const std::string& detail)
{
    Counters& current = counters();
    ++current.checks;

    if (passed) {
        return;
    }

    ++current.failures;
    current.currentFailed = true;
    std::printf("    FAILED %s:%d  %s  %s\n", where.file, where.line, expression.c_str(), detail.c_str());
}

std::string describe(const std::wstring& value)
{
    return "\"" + dl::toUtf8(value) + "\"";
}

std::string describe(std::wstring_view value)
{
    return describe(std::wstring(value));
}

std::string describe(const std::string& value)
{
    return "\"" + value + "\"";
}

std::string describe(const char* value)
{
    return describe(std::string(value));
}

std::string describe(const wchar_t* value)
{
    return describe(std::wstring(value));
}

std::string describe(bool value)
{
    if (value) {
        return "true";
    }

    return "false";
}

std::string describe(int value)
{
    return std::to_string(value);
}

std::string describe(int64_t value)
{
    return std::to_string(value);
}

std::string describe(uint64_t value)
{
    return std::to_string(value);
}

std::string describe(uint32_t value)
{
    return std::to_string(value);
}

std::string describe(double value)
{
    return std::format("{}", value);
}

namespace {

// Each test runs twice: the first run warms caches and statics, and the second one must give back
// everything it took. Handles are always measured; heap memory only in Debug (CRT debug heap).
struct ResourceSnapshot
{
#ifdef _DEBUG
    _CrtMemState heap{};
#endif
    DWORD handles = 0;
};

ResourceSnapshot snapshot()
{
    ResourceSnapshot result;
#ifdef _DEBUG
    _CrtMemCheckpoint(&result.heap);
#endif
    GetProcessHandleCount(GetCurrentProcess(), &result.handles);

    return result;
}

// Slack for handles Windows itself opens and closes in the background (thread pool, WinHTTP).
constexpr long HANDLE_SLACK = 8;

bool leaked(const char* name, const ResourceSnapshot& before, const ResourceSnapshot& after)
{
    bool found = false;
#ifdef _DEBUG
    _CrtMemState difference{};

    if (_CrtMemDifference(&difference, &before.heap, &after.heap) && difference.lCounts[_NORMAL_BLOCK] > 0) {
        std::printf("    LEAKED %s: %zu blocks, %zu bytes\n", name, difference.lCounts[_NORMAL_BLOCK],
                    difference.lSizes[_NORMAL_BLOCK]);
        found = true;
    }
#endif
    const long extraHandles = static_cast<long>(after.handles) - static_cast<long>(before.handles);

    if (extraHandles > HANDLE_SLACK) {
        std::printf("    LEAKED %s: %ld handles\n", name, extraHandles);
        found = true;
    }

    return found;
}

// The first round warms what Windows opens only once (WinHTTP session, crypto
// libraries); only the second one is measured.
bool runChecked(const test::Case& testCase)
{
    testCase.run();
    const ResourceSnapshot before = snapshot();
    testCase.run();
    const ResourceSnapshot after = snapshot();

    return !leaked(testCase.name, before, after);
}

std::wstring tempDirectory()
{
    std::wstring path(MAX_PATH + 1, L'\0');
    const DWORD length = GetTempPathW(static_cast<DWORD>(path.size()), path.data());
    path.resize(length);

    return path;
}

// Own data folder and channel: tests never talk to a real open Downloader. Tests also pick the
// language they need, so nothing from outside gets in the way.
void isolate()
{
    SetConsoleOutputCP(CP_UTF8);
    SetEnvironmentVariableW(L"DOWNLOADER_LANGUAGE", nullptr);
    const std::wstring dataDirectory = std::format(L"{}downloader-unit-{}", tempDirectory(), GetCurrentProcessId());
    SetEnvironmentVariableW(L"DOWNLOADER_DATA_DIR", dataDirectory.c_str());
    dl::useLanguage(L"en-US");
}

int runAll()
{
    isolate();
    int failedCases = 0;
    Counters& current = counters();

    for (const Case& testCase : registry()) {
        current.currentFailed = false;
        const bool clean = runChecked(testCase);

        if (current.currentFailed || !clean) {
            ++failedCases;
            std::printf("[FAIL] %s\n", testCase.name);
            continue;
        }

        std::printf("[   ok] %s\n", testCase.name);
    }

    std::printf("\n%zu tests, %d checks, %d failures\n", registry().size(), current.checks, current.failures);

    if (failedCases > 0) {
        return 1;
    }

    return 0;
}

} // namespace

} // namespace test

namespace {

// UnitTests.exe --live-connections <url> <folder>
constexpr size_t LIVE_ARGUMENT_COUNT = 3;

// The arguments after the program name.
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

} // namespace

int main()
{
    try {
        const std::vector<std::wstring> arguments = commandLineArguments();

        if (arguments.size() == LIVE_ARGUMENT_COUNT && arguments.at(0) == L"--live-connections") {
            test::isolate();
            return test::runLiveConnections(arguments.at(1), arguments.at(2));
        }

        return test::runAll();
    } catch (const std::exception& error) {
        test::printFailure("[FAIL] a test threw: ", error.what());
        return 1;
    } catch (...) {
        test::printFailure("[FAIL] a test threw an unknown exception", "");
        return 1;
    }
}
