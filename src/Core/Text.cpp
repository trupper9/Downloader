#include "Text.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <format>

namespace dl {

namespace {

constexpr int INVALID_HEX = -1;
constexpr int HEX_DIGITS_AFTER_PERCENT = 2;
constexpr int HEX_BASE = 16;
constexpr int HEX_LETTER_OFFSET = 10;
constexpr uint64_t DECIMAL_BASE = 10;
constexpr size_t MAX_FILE_NAME_LENGTH = 200;
constexpr wchar_t FIRST_PRINTABLE = 0x20;
constexpr std::wstring_view DEFAULT_FILE_NAME = L"download";
constexpr std::wstring_view INVALID_FILE_CHARS = L"<>:\"/\\|?*";
constexpr std::array<std::wstring_view, 22> RESERVED_NAMES = {
    L"con",  L"prn",  L"aux",  L"nul",  L"com1", L"com2", L"com3", L"com4",
    L"com5", L"com6", L"com7", L"com8", L"com9", L"lpt1", L"lpt2", L"lpt3",
    L"lpt4", L"lpt5", L"lpt6", L"lpt7", L"lpt8", L"lpt9"};
constexpr std::array<std::wstring_view, 5> BYTE_UNITS = {L"B", L"KB", L"MB", L"GB", L"TB"};
constexpr double BYTES_PER_UNIT = 1024.0;

int hexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + HEX_LETTER_OFFSET;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + HEX_LETTER_OFFSET;
    }
    return INVALID_HEX;
}

// Valor do byte de um "%XX" que começa em `index`, ou INVALID_HEX se não for um escape.
int percentEscapeAt(const std::string& bytes, size_t index)
{
    if (bytes[index] != '%' || index + HEX_DIGITS_AFTER_PERCENT >= bytes.size()) {
        return INVALID_HEX;
    }
    const int high = hexValue(bytes[index + 1]);
    const int low = hexValue(bytes[index + 2]);
    if (high == INVALID_HEX || low == INVALID_HEX) {
        return INVALID_HEX;
    }
    return high * HEX_BASE + low;
}

bool isInvalidFileChar(wchar_t c)
{
    return c < FIRST_PRINTABLE || INVALID_FILE_CHARS.find(c) != std::wstring_view::npos;
}

bool isReservedName(std::wstring_view name)
{
    const std::wstring stem = toLower(name.substr(0, name.find(L'.')));
    return std::find(RESERVED_NAMES.begin(), RESERVED_NAMES.end(), stem) != RESERVED_NAMES.end();
}

std::wstring_view valueUntilSemicolon(std::wstring_view text)
{
    return text.substr(0, text.find(L';'));
}

std::wstring unquote(std::wstring_view value)
{
    const std::wstring trimmed = trim(value);
    if (trimmed.size() < 2 || trimmed.front() != L'"') {
        return trimmed;
    }
    std::wstring result;
    for (size_t i = 1; i < trimmed.size(); ++i) {
        const wchar_t c = trimmed[i];
        if (c == L'"') {
            return result;
        }
        if (c == L'\\' && i + 1 < trimmed.size()) {
            ++i;
        }
        result.push_back(trimmed[i]);
    }
    return result;
}

std::wstring decodeExtendedValue(std::wstring_view value)
{
    // Formato RFC 5987: charset'idioma'valor-codificado
    const std::wstring trimmed = trim(value);
    const size_t firstQuote = trimmed.find(L'\'');
    if (firstQuote == std::wstring::npos) {
        return percentDecode(trimmed);
    }
    const size_t secondQuote = trimmed.find(L'\'', firstQuote + 1);
    if (secondQuote == std::wstring::npos) {
        return percentDecode(trimmed);
    }
    return percentDecode(std::wstring_view(trimmed).substr(secondQuote + 1));
}

}  // namespace

std::string toUtf8(std::wstring_view text)
{
    if (text.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size,
                        nullptr, nullptr);
    return result;
}

std::wstring fromUtf8(std::string_view text)
{
    if (text.empty()) {
        return {};
    }
    const int size =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size);
    return result;
}

std::wstring trim(std::wstring_view text)
{
    const size_t first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring_view::npos) {
        return {};
    }
    const size_t last = text.find_last_not_of(L" \t\r\n");
    return std::wstring(text.substr(first, last - first + 1));
}

std::wstring toLower(std::wstring_view text)
{
    std::wstring result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return result;
}

bool startsWith(std::wstring_view text, std::wstring_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

std::optional<uint64_t> parseUnsigned(std::wstring_view text)
{
    const std::wstring trimmed = trim(text);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    uint64_t value = 0;
    for (const wchar_t c : trimmed) {
        if (c < L'0' || c > L'9') {
            return std::nullopt;
        }
        value = value * DECIMAL_BASE + static_cast<uint64_t>(c - L'0');
    }
    return value;
}

std::wstring percentDecode(std::wstring_view text)
{
    const std::string bytes = toUtf8(text);
    std::string decoded;
    decoded.reserve(bytes.size());
    for (size_t i = 0; i < bytes.size(); ++i) {
        const int value = percentEscapeAt(bytes, i);
        if (value == INVALID_HEX) {
            decoded.push_back(bytes[i]);
            continue;
        }
        decoded.push_back(static_cast<char>(value));
        i += HEX_DIGITS_AFTER_PERCENT;
    }
    return fromUtf8(decoded);
}

std::wstring sanitizeFileName(std::wstring_view name)
{
    std::wstring result(name.substr(0, MAX_FILE_NAME_LENGTH));
    std::replace_if(result.begin(), result.end(), isInvalidFileChar, L'_');
    while (!result.empty() && (result.back() == L'.' || result.back() == L' ')) {
        result.pop_back();
    }
    result = trim(result);
    if (result.empty()) {
        return std::wstring(DEFAULT_FILE_NAME);
    }
    if (isReservedName(result)) {
        return L"_" + result;
    }
    return result;
}

std::wstring fileNameFromUrl(std::wstring_view url)
{
    constexpr std::wstring_view SCHEME_SEPARATOR = L"://";
    size_t hostStart = 0;
    const size_t schemeEnd = url.find(SCHEME_SEPARATOR);
    if (schemeEnd != std::wstring_view::npos) {
        hostStart = schemeEnd + SCHEME_SEPARATOR.size();
    }
    const size_t pathStart = url.find(L'/', hostStart);
    if (pathStart == std::wstring_view::npos) {
        return {};
    }
    std::wstring_view path = url.substr(pathStart);
    path = path.substr(0, path.find_first_of(L"?#"));
    const size_t lastSlash = path.rfind(L'/');
    return percentDecode(path.substr(lastSlash + 1));
}

std::wstring fileNameFromContentDisposition(std::wstring_view header)
{
    const std::wstring lower = toLower(header);
    constexpr std::wstring_view EXTENDED_KEY = L"filename*=";
    constexpr std::wstring_view PLAIN_KEY = L"filename=";

    const size_t extended = lower.find(EXTENDED_KEY);
    if (extended != std::wstring::npos) {
        return decodeExtendedValue(valueUntilSemicolon(header.substr(extended + EXTENDED_KEY.size())));
    }
    const size_t plain = lower.find(PLAIN_KEY);
    if (plain == std::wstring::npos) {
        return {};
    }
    return unquote(header.substr(plain + PLAIN_KEY.size()));
}

std::wstring formatBytes(uint64_t bytes)
{
    double value = static_cast<double>(bytes);
    size_t unit = 0;
    while (value >= BYTES_PER_UNIT && unit + 1 < BYTE_UNITS.size()) {
        value /= BYTES_PER_UNIT;
        ++unit;
    }
    if (unit == 0) {
        return std::format(L"{} {}", bytes, BYTE_UNITS[unit]);
    }
    std::wstring number = std::format(L"{:.1f}", value);
    std::replace(number.begin(), number.end(), L'.', L',');
    return number + L" " + std::wstring(BYTE_UNITS[unit]);
}

std::wstring formatDuration(uint64_t seconds)
{
    constexpr uint64_t SECONDS_PER_MINUTE = 60;
    constexpr uint64_t SECONDS_PER_HOUR = 3600;
    if (seconds < SECONDS_PER_MINUTE) {
        return std::format(L"{} s", seconds);
    }
    if (seconds < SECONDS_PER_HOUR) {
        return std::format(L"{} min {:02} s", seconds / SECONDS_PER_MINUTE, seconds % SECONDS_PER_MINUTE);
    }
    return std::format(L"{} h {:02} min", seconds / SECONDS_PER_HOUR, (seconds % SECONDS_PER_HOUR) / SECONDS_PER_MINUTE);
}

}  // namespace dl
