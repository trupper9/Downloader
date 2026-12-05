// UnitTests.exe - Core tests (text, URLs, languages, segments, state, settings,
// secrets, mark of the web and the local channel). Exits with 1 if any fails.

#include "Check.h"

#include "Localization.h"
#include "Text.h"

#include <windows.h>

#include <fcntl.h>
#include <io.h>

#include <crtdbg.h>

#include <cstdio>
#include <format>

namespace test {

namespace {

int g_failures = 0;
int g_checks = 0;
bool g_currentFailed = false;

}  // namespace

std::vector<Case>& registry()
{
    static std::vector<Case> cases;
    return cases;
}

Registrar::Registrar(const char* name, TestFunction run)
{
    registry().push_back(Case{name, run});
}

void report(bool passed, const char* file, int line, const std::string& expression, const std::string& detail)
{
    ++g_checks;

    if (passed) {
        return;
    }

    ++g_failures;
    g_currentFailed = true;
    std::printf("    FAILED %s:%d  %s  %s\n", file, line, expression.c_str(), detail.c_str());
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
struct ResourceSnapshot {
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
        std::printf("    VAZOU %s: %zu blocos, %zu bytes\n", name, difference.lCounts[_NORMAL_BLOCK],
                    difference.lSizes[_NORMAL_BLOCK]);
        found = true;
    }
#endif
    const long extraHandles = static_cast<long>(after.handles) - static_cast<long>(before.handles);

    if (extraHandles > HANDLE_SLACK) {
        std::printf("    VAZOU %s: %ld handles\n", name, extraHandles);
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

}  // namespace

}  // namespace test

int main()
{
    SetConsoleOutputCP(CP_UTF8);

    // Tests pick the language they need; nothing from outside gets in the way.
    SetEnvironmentVariableW(L"DOWNLOADER_LANGUAGE", nullptr);

    // Own data folder and channel: tests never talk to a real open Downloader.
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    const std::wstring dataDirectory = std::format(L"{}downloader-unit-{}", temp, GetCurrentProcessId());
    SetEnvironmentVariableW(L"DOWNLOADER_DATA_DIR", dataDirectory.c_str());
    dl::useLanguage(L"en-US");

    int failedCases = 0;

    for (const test::Case& testCase : test::registry()) {
        test::g_currentFailed = false;
        const bool clean = test::runChecked(testCase);

        if (test::g_currentFailed || !clean) {
            ++failedCases;
            std::printf("[FAIL] %s\n", testCase.name);
            continue;
        }

        std::printf("[   ok] %s\n", testCase.name);
    }

    std::printf("\n%zu tests, %d checks, %d failures\n", test::registry().size(), test::g_checks, test::g_failures);

    if (failedCases > 0) {
        return 1;
    }

    return 0;
}
