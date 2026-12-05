#include "Remote.h"

#include "Localization.h"
#include "Text.h"

#include <array>
#include <format>

namespace dl {

namespace {

constexpr uint32_t HTTP_CLIENT_ERROR_FIRST = 400;
constexpr uint32_t HTTP_SERVER_ERROR_FIRST = 500;

// "bytes 0-0/12345" -> 12345; "bytes */12345" too; "bytes 0-0/*" -> empty.
std::optional<uint64_t> totalFromContentRange(const std::wstring& header)
{
    const size_t slash = header.rfind(L'/');

    if (slash == std::wstring::npos) {
        return std::nullopt;
    }

    return parseUnsigned(std::wstring_view(header).substr(slash + 1));
}

std::wstring suggestFileName(const std::wstring& contentDisposition, const std::wstring& finalUrl,
                             const std::wstring& originalUrl)
{
    const std::array<std::wstring, 3> candidates = {
        fileNameFromContentDisposition(contentDisposition),
        fileNameFromUrl(finalUrl),
        fileNameFromUrl(originalUrl),
    };

    for (const std::wstring& candidate : candidates) {
        if (!trim(candidate).empty()) {
            return sanitizeFileName(candidate);
        }
    }

    return sanitizeFileName(L"");
}

}  // namespace

RequestSpec probeRequest(const std::wstring& url, const std::vector<std::wstring>& headers)
{
    return RequestSpec{.url = url, .headers = headers, .range = ByteRange{.first = 0, .last = 0}, .ifRange = L""};
}

ProbeResult describeProbeResponse(const HttpRequest& http, const std::wstring& originalUrl)
{
    const uint32_t status = http.status();

    if (status != HTTP_OK && status != HTTP_PARTIAL) {
        return ProbeResult{.file = std::nullopt, .error = httpError(status), .permanent = isPermanentHttpError(status)};
    }

    RemoteFile remote;
    remote.finalUrl = http.finalUrl();
    remote.etag = http.header(L"ETag");
    remote.lastModified = http.header(L"Last-Modified");
    remote.suggestedName = suggestFileName(http.header(L"Content-Disposition"), remote.finalUrl, originalUrl);
    remote.totalSize = parseUnsigned(http.header(L"Content-Length"));

    if (status == HTTP_PARTIAL) {
        remote.totalSize = totalFromContentRange(http.header(L"Content-Range"));
        remote.rangeable = remote.totalSize.has_value();
    }

    return ProbeResult{.file = remote, .error = L"", .permanent = false};
}

ProbeResult probeRemote(const HttpSession& session, const std::wstring& url, const std::vector<std::wstring>& headers)
{
    HttpRequest http(session, probeRequest(url, headers));

    if (!http.send()) {
        return ProbeResult{.file = std::nullopt, .error = http.lastError(), .permanent = false};
    }

    return describeProbeResponse(http, url);
}

std::wstring httpError(uint32_t status)
{
    return trf("error.http", status);
}

bool isPermanentHttpError(uint32_t status)
{
    const bool clientError = status >= HTTP_CLIENT_ERROR_FIRST && status < HTTP_SERVER_ERROR_FIRST;
    return clientError && status != HTTP_REQUEST_TIMEOUT && status != HTTP_TOO_MANY_REQUESTS;
}

std::optional<uint64_t> firstByteFromContentRange(const std::wstring& header)
{
    const size_t space = header.find(L' ');
    const size_t dash = header.find(L'-');

    if (space == std::wstring::npos || dash == std::wstring::npos || dash < space) {
        return std::nullopt;
    }

    return parseUnsigned(std::wstring_view(header).substr(space + 1, dash - space - 1));
}

}  // namespace dl
