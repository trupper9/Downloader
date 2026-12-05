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

struct Case {
    const char* name;
    TestFunction run;
};

std::vector<Case>& registry();

struct Registrar {
    Registrar(const char* name, TestFunction run);
};

void report(bool passed, const char* file, int line, const std::string& expression, const std::string& detail);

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
        return "(vazio)";
    }

    return describe(*value);
}

template <typename Actual, typename Expected>
void checkEqual(const Actual& actual, const Expected& expected, const char* file, int line, const char* expression)
{
    const bool passed = actual == expected;
    report(passed, file, line, expression, "got " + describe(actual) + ", expected " + describe(expected));
}

}  // namespace test

#define TEST_CASE(name)                                                   \
    static void name();                                                   \
    static const test::Registrar name##Registrar(#name, name);            \
    static void name()

#define CHECK(condition) test::report(static_cast<bool>(condition), __FILE__, __LINE__, #condition, "")
#define CHECK_EQ(actual, expected) test::checkEqual((actual), (expected), __FILE__, __LINE__, #actual)

#endif  // DOWNLOADER_TESTS_CHECK_H
