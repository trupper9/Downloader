#include "Environment.h"

#include <windows.h>

namespace dl {

std::wstring environmentValue(const std::wstring& name)
{
    // The first call asks for the size (with the final zero); the value can change between the
    // two calls, so a second answer that does not fit counts as not set.
    const DWORD size = GetEnvironmentVariableW(name.c_str(), nullptr, 0);

    if (size == 0) {
        return {};
    }

    std::wstring value(size, L'\0');
    const DWORD length = GetEnvironmentVariableW(name.c_str(), value.data(), size);

    if (length == 0 || length >= size) {
        return {};
    }

    value.resize(length);

    return value;
}

bool isEnvironmentSwitchOn(const std::wstring& name)
{
    return environmentValue(name) == L"1";
}

}  // namespace dl
