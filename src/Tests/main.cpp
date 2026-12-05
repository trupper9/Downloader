// UnitTests.exe — testes do Core (texto, URLs, idiomas, segmentos, estado, configurações,
// segredos, marca da web e o canal local). Sai com 1 se algum falhar.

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
    std::printf("    FALHOU %s:%d  %s  %s\n", file, line, expression.c_str(), detail.c_str());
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

// Cada teste roda duas vezes: a primeira aquece caches e estáticos, e a segunda tem que devolver tudo
// o que pegou. Handles são medidos sempre; memória do heap só em Debug (heap de depuração do CRT).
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

// Folga para handles que o próprio Windows abre e fecha em segundo plano (pool de threads, WinHTTP).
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

// A primeira rodada aquece o que o Windows abre uma vez só (sessão WinHTTP, bibliotecas de
// criptografia); só a segunda é medida.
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

    // Os testes escolhem o idioma que precisam; nada de fora interfere.
    SetEnvironmentVariableW(L"DOWNLOADER_LANGUAGE", nullptr);

    // Pasta de dados e canal próprios: os testes nunca falam com um Downloader aberto de verdade.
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
            std::printf("[FALHA] %s\n", testCase.name);
            continue;
        }

        std::printf("[   ok] %s\n", testCase.name);
    }

    std::printf("\n%zu testes, %d verificações, %d falhas\n", test::registry().size(), test::g_checks, test::g_failures);

    if (failedCases > 0) {
        return 1;
    }

    return 0;
}
