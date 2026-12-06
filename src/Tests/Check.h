#ifndef DOWNLOADER_TESTS_CHECK_H
#define DOWNLOADER_TESTS_CHECK_H

// Tiny test harness with no dependencies: each TEST_CASE registers itself and main runs them all.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace test {

using TestFunction = void (*)();

struct Case
{
    const char* name;
    TestFunction run;
};

std::vector<Case>& registry();

struct Registrar
{
    Registrar(const char* name, TestFunction run) noexcept;
};

// Where a check is written in the source.
struct Location
{
    const char* file = "";
    int line = 0;
};

void report(bool passed, const Location& where, const std::string& expression, const std::string& detail);
void printFailure(const char* text, const char* detail) noexcept;

std::string describe(const std::wstring& value);
std::string describe(std::wstring_view value);
std::string describe(const std::string& value);
std::string describe(const char* value);
std::string describe(const wchar_t* value);
std::string describe(bool value);
std::string describe(int value);
std::string describe(int64_t value);
std::string describe(uint64_t value);
std::string describe(uint32_t value);
std::string describe(double value);

template <typename Value>
std::string describe(const std::optional<Value>& value)
{
    if (!value) {
        return "(empty)";
    }

    return describe(*value);
}

template <typename Actual, typename Expected>
void checkEqual(const Actual& actual, const Expected& expected, const Location& where, const char* expression)
{
    const bool passed = actual == expected;
    report(passed, where, expression, "got " + describe(actual) + ", expected " + describe(expected));
}

} // namespace test

// Each test is a static function of its own type in an unnamed namespace, registered before main.
#define TEST_CASE(name)                                                                                                \
    namespace {                                                                                                        \
    struct name##Case                                                                                                  \
    {                                                                                                                  \
        static void run();                                                                                             \
    };                                                                                                                 \
    const test::Registrar name##Registrar(#name, &name##Case::run);                                                    \
    }                                                                                                                  \
    void name##Case::run()

#define CHECK(condition) test::report(static_cast<bool>(condition), test::Location{__FILE__, __LINE__}, #condition, "")
#define CHECK_EQ(actual, expected) test::checkEqual((actual), (expected), test::Location{__FILE__, __LINE__}, #actual)

#endif // DOWNLOADER_TESTS_CHECK_H
