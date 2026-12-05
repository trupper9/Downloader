#ifndef DOWNLOADER_CORE_TEXT_H
#define DOWNLOADER_CORE_TEXT_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dl {

std::string toUtf8(std::wstring_view text);
std::wstring fromUtf8(std::string_view text);

std::wstring trim(std::wstring_view text);
std::wstring toLower(std::wstring_view text);
bool startsWith(std::wstring_view text, std::wstring_view prefix);
std::optional<uint64_t> parseUnsigned(std::wstring_view text);

// Decodes %XX as UTF-8 bytes.
std::wstring percentDecode(std::wstring_view text);

// Replaces characters Windows forbids with '_' and uses a default name when empty.
std::wstring sanitizeFileName(std::wstring_view name);

// Last segment of the URL path, without query or fragment.
std::wstring fileNameFromUrl(std::wstring_view url);

// Reads filename*= (RFC 5987) or filename= from Content-Disposition.
std::wstring fileNameFromContentDisposition(std::wstring_view header);

// Removes line breaks and other control characters: a value from outside cannot
// make up new HTTP headers ("value\r\nX-Other: ...").
std::wstring withoutControlChars(std::wstring_view text);

// Text ready to go between quotes in JSON (UTF-8): escapes quotes, backslashes and controls.
std::string jsonEscaped(std::wstring_view text);

// Absolute URL from a relative Location ("/x", "//host/x", "x", "?q") and the current URL.
std::wstring resolveUrl(std::wstring_view base, std::wstring_view reference);

// "https://example.com:443": scheme, host and port, without user/password, path or query.
// Cookies and passwords only follow a redirect when the origin does not change.
std::wstring urlOrigin(std::wstring_view url);

// "1,5 MB", "820 KB"...
std::wstring formatBytes(uint64_t bytes);

// "45 s", "3 min 20 s", "2 h 05 min"
std::wstring formatDuration(uint64_t seconds);

}  // namespace dl

#endif  // DOWNLOADER_CORE_TEXT_H
