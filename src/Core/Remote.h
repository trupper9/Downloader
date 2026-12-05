#ifndef DOWNLOADER_CORE_REMOTE_H
#define DOWNLOADER_CORE_REMOTE_H

#include "Http.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dl {

constexpr uint32_t HTTP_OK = 200;
constexpr uint32_t HTTP_PARTIAL = 206;
constexpr uint32_t HTTP_REQUEST_TIMEOUT = 408;
constexpr uint32_t HTTP_TOO_MANY_REQUESTS = 429;
constexpr uint32_t HTTP_SERVICE_UNAVAILABLE = 503;

// What the server says about the file before the download.
struct RemoteFile {
    std::wstring finalUrl;  // after the redirects
    std::optional<uint64_t> totalSize;
    bool rangeable = false;  // accepts Range, so the download can be split and resumed
    std::wstring etag;
    std::wstring lastModified;
    std::wstring suggestedName;
};

struct ProbeResult {
    std::optional<RemoteFile> file;
    std::wstring error;
    bool permanent = false;  // an error that retrying will not fix (404, 403...)
};

// Asking for only the first byte shows whether the server accepts Range and the total size.
RequestSpec probeRequest(const std::wstring& url, const std::vector<std::wstring>& headers);

// Reads the probeRequest answer. Use after a successful send().
ProbeResult describeProbeResponse(const HttpRequest& http, const std::wstring& originalUrl);

// Full synchronous probe (so the capture window can show the name and size).
ProbeResult probeRemote(const HttpSession& session, const std::wstring& url, const std::vector<std::wstring>& headers);

std::wstring httpError(uint32_t status);
bool isPermanentHttpError(uint32_t status);
std::optional<uint64_t> firstByteFromContentRange(const std::wstring& header);

}  // namespace dl

#endif  // DOWNLOADER_CORE_REMOTE_H
