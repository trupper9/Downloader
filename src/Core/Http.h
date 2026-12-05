#ifndef DOWNLOADER_CORE_HTTP_H
#define DOWNLOADER_CORE_HTTP_H

#include <windows.h>
#include <winhttp.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dl {

constexpr std::wstring_view DEFAULT_USER_AGENT = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) Downloader/0.1";

// Session proxy: the Windows one, none, or a custom server ("http=h:p;https=h:p" or "socks=h:p").
struct ProxyConfig {
    enum class Kind { System, Direct, Named };
    Kind kind = Kind::System;
    std::wstring server;
};

struct Credentials {
    std::wstring user;
    std::wstring password;
};

// Shared WinHTTP session. It holds the pool of keep-alive connections, so
// back-to-back requests to the same server reuse the socket (and the TLS handshake).
class HttpSession {
public:
    explicit HttpSession(const std::wstring& userAgent, const ProxyConfig& proxy = {});
    ~HttpSession();
    HttpSession(const HttpSession&) = delete;
    HttpSession& operator=(const HttpSession&) = delete;

    HINTERNET handle() const;

private:
    HINTERNET m_session = nullptr;
};

struct ByteRange {
    uint64_t first = 0;
    std::optional<uint64_t> last;  // inclusive; empty means "to the end"
};

struct RequestSpec {
    std::wstring url;
    std::vector<std::wstring> headers;  // "Name: value"
    std::optional<ByteRange> range;
    std::wstring ifRange;
    std::optional<Credentials> login;  // used if the server asks for authentication (401)
};

// A synchronous GET request. cancel() can be called from another thread to
// stop a blocked send()/read().
// Redirects are followed here (not by WinHTTP): changing origin drops Cookie,
// Authorization and the site login, and HTTPS never falls back to HTTP.
class HttpRequest {
public:
    HttpRequest(const HttpSession& session, RequestSpec spec);
    ~HttpRequest();
    HttpRequest(const HttpRequest&) = delete;
    HttpRequest& operator=(const HttpRequest&) = delete;

    // Sends and receives the response headers. Returns false on error (see lastError()).
    bool send();
    uint32_t status() const;
    std::wstring header(const std::wstring& name) const;
    std::wstring finalUrl() const;

    // Bytes read; 0 = end of the body; std::nullopt = error or cancel.
    std::optional<uint32_t> read(uint8_t* buffer, uint32_t capacity);

    void cancel();
    const std::wstring& lastError() const;

private:
    HINTERNET currentRequest() const;
    bool fail(std::string_view stepKey);  // key of the step in Localization
    bool sendCurrent();
    bool sendOnce(HINTERNET request);
    bool answerAuthentication(HINTERNET request);
    std::optional<std::wstring> redirectTarget() const;
    bool followRedirect(const std::wstring& next);
    void closeHandles();

    const HttpSession& m_session;
    RequestSpec m_spec;
    std::wstring m_url;  // changes on every redirect followed
    mutable std::mutex m_mutex;
    HINTERNET m_connect = nullptr;
    HINTERNET m_request = nullptr;
    bool m_cancelled = false;
    uint32_t m_status = 0;
    std::wstring m_lastError;
};

std::wstring describeSystemError(DWORD code);

// If spec.url has another origin than `originalUrl`, removes Cookie, Authorization and the login.
void keepOnlyForOrigin(RequestSpec& spec, const std::wstring& originalUrl);

}  // namespace dl

#endif  // DOWNLOADER_CORE_HTTP_H
