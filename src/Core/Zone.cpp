#include "Zone.h"

#include "Text.h"

#include <windows.h>

#include <algorithm>

namespace dl {

namespace {

constexpr std::wstring_view ZONE_STREAM = L":Zone.Identifier";
constexpr std::wstring_view REFERER_PREFIX = L"referer:";
constexpr std::wstring_view SCHEME_SEPARATOR = L"://";
constexpr std::wstring_view AUTHORITY_END = L"/?#";
constexpr std::string_view INTERNET_ZONE = "[ZoneTransfer]\r\nZoneId=3\r\n";

// "https://user:password@host/x" -> "https://host/x": the mark must not keep passwords.
std::wstring withoutCredentials(const std::wstring& url)
{
    const size_t start = url.find(SCHEME_SEPARATOR);

    if (start == std::wstring::npos) {
        return url;
    }

    const size_t authorityStart = start + SCHEME_SEPARATOR.size();
    const size_t authorityEnd = std::min(url.find_first_of(AUTHORITY_END, authorityStart), url.size());
    const size_t at = url.rfind(L'@', authorityEnd);

    if (at == std::wstring::npos || at < authorityStart) {
        return url;
    }

    return url.substr(0, authorityStart) + url.substr(at + 1);
}

std::string line(std::string_view key, const std::wstring& url)
{
    const std::wstring clean = withoutControlChars(withoutCredentials(url));

    if (clean.empty()) {
        return {};
    }

    return std::string(key) + "=" + toUtf8(clean) + "\r\n";
}

}  // namespace

std::string zoneIdentifierFor(const std::wstring& url, const std::wstring& referrer)
{
    return std::string(INTERNET_ZONE) + line("ReferrerUrl", referrer) + line("HostUrl", url);
}

bool markFromInternet(const std::wstring& path, const std::wstring& url, const std::wstring& referrer)
{
    const std::wstring stream = path + std::wstring(ZONE_STREAM);
    HANDLE file = CreateFileW(stream.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    const std::string content = zoneIdentifierFor(url, referrer);
    DWORD written = 0;
    const bool ok = (WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) != 0) &&
                    written == content.size();
    CloseHandle(file);

    return ok;
}

std::wstring referrerOf(const std::vector<std::wstring>& headers)
{
    for (const std::wstring& header : headers) {
        if (toLower(header).starts_with(REFERER_PREFIX)) {
            return trim(std::wstring_view(header).substr(REFERER_PREFIX.size()));
        }
    }

    return {};
}

}  // namespace dl
