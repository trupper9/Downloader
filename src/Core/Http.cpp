#include "Http.h"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>

#include "Localization.h"
#include "Text.h"

#pragma comment(lib, "winhttp.lib")

namespace dl {

namespace {

constexpr int RESOLVE_TIMEOUT_MS = 15000;
constexpr int CONNECT_TIMEOUT_MS = 15000;
constexpr int SEND_TIMEOUT_MS = 30000;
constexpr int RECEIVE_TIMEOUT_MS = 30000;
constexpr DWORD MAX_CONNECTIONS_PER_SERVER = 64;
constexpr DWORD ADD_OR_REPLACE_HEADER = WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE;
constexpr int MAX_REDIRECTS = 10;
// System error messages are one or two short sentences.
constexpr size_t SYSTEM_MESSAGE_CAPACITY = 1024;
constexpr std::array<uint32_t, 5> REDIRECT_STATUSES = {301, 302, 303, 307, 308};
constexpr std::array<std::wstring_view, 2> ORIGIN_BOUND_HEADERS = {L"cookie:", L"authorization:"};
constexpr DWORD MODERN_TLS = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
constexpr DWORD MINIMUM_TLS = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;

bool isOriginBound(const std::wstring& header)
{
    const std::wstring lower = toLower(header);

    return std::ranges::any_of(ORIGIN_BOUND_HEADERS,
                               [&lower](std::wstring_view name) { return lower.starts_with(name); });
}

struct UrlParts
{
    std::wstring host;
    std::wstring pathAndQuery;
    INTERNET_PORT port = 0;
    bool secure = false;
};

std::optional<UrlParts> crackUrl(const std::wstring& url)
{
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);
    components.dwSchemeLength = static_cast<DWORD>(-1);

    if (WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components) == 0) {
        return std::nullopt;
    }

    // Web only: no file://, ftp:// and the like, not even from a redirect.
    if (components.nScheme != INTERNET_SCHEME_HTTP && components.nScheme != INTERNET_SCHEME_HTTPS) {
        return std::nullopt;
    }

    UrlParts parts;
    parts.host.assign(components.lpszHostName, components.dwHostNameLength);
    parts.pathAndQuery.assign(components.lpszUrlPath, components.dwUrlPathLength);
    parts.pathAndQuery.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    parts.port = components.nPort;
    parts.secure = components.nScheme == INTERNET_SCHEME_HTTPS;

    if (parts.pathAndQuery.empty()) {
        parts.pathAndQuery = L"/";
    }

    return parts;
}

std::wstring rangeHeader(const ByteRange& range)
{
    if (!range.last) {
        return std::format(L"Range: bytes={}-", range.first);
    }

    return std::format(L"Range: bytes={}-{}", range.first, *range.last);
}

std::vector<std::wstring> allHeaders(const RequestSpec& spec)
{
    std::vector<std::wstring> headers;
    headers.reserve(spec.headers.size() + 1);

    for (const std::wstring& header : spec.headers) {
        headers.push_back(withoutControlChars(header));
    }

    if (spec.range) {
        headers.push_back(rangeHeader(*spec.range));
    }

    if (!spec.ifRange.empty()) {
        headers.push_back(L"If-Range: " + spec.ifRange);
    }

    return headers;
}

DWORD openRequestFlags(bool secure)
{
    DWORD flags = WINHTTP_FLAG_REFRESH;

    if (secure) {
        flags |= WINHTTP_FLAG_SECURE;
    }

    return flags;
}

constexpr uint32_t HTTP_UNAUTHORIZED = 401;

struct AccessType
{
    ProxyConfig::Kind kind;
    DWORD access;
};

constexpr std::array<AccessType, 3> ACCESS_TYPES = {{
    {.kind = ProxyConfig::Kind::System, .access = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY},
    {.kind = ProxyConfig::Kind::Direct, .access = WINHTTP_ACCESS_TYPE_NO_PROXY},
    {.kind = ProxyConfig::Kind::Named, .access = WINHTTP_ACCESS_TYPE_NAMED_PROXY},
}};

HINTERNET openSession(const std::wstring& userAgent, const ProxyConfig& proxy)
{
    const auto type =
        std::ranges::find_if(ACCESS_TYPES, [&proxy](const AccessType& entry) { return entry.kind == proxy.kind; });

    if (type->kind != ProxyConfig::Kind::Named || proxy.server.empty()) {
        return WinHttpOpen(userAgent.c_str(), type->access, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }

    return WinHttpOpen(userAgent.c_str(), WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.server.c_str(), L"<local>", 0);
}

// From the strongest scheme to the weakest: the first one the server accepts is used.
constexpr std::array<DWORD, 4> AUTH_PREFERENCE = {WINHTTP_AUTH_SCHEME_NEGOTIATE, WINHTTP_AUTH_SCHEME_NTLM,
                                                  WINHTTP_AUTH_SCHEME_DIGEST, WINHTTP_AUTH_SCHEME_BASIC};

} // namespace

void keepOnlyForOrigin(RequestSpec& spec, const std::wstring& originalUrl)
{
    if (urlOrigin(spec.url) == urlOrigin(originalUrl)) {
        return;
    }

    std::erase_if(spec.headers, isOriginBound);
    spec.login.reset();
}

std::wstring describeSystemError(DWORD code)
{
    DWORD flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    HMODULE module = nullptr;

    if (code >= WINHTTP_ERROR_BASE && code <= WINHTTP_ERROR_LAST) {
        module = GetModuleHandleW(L"winhttp.dll");
        flags |= FORMAT_MESSAGE_FROM_HMODULE;
    }

    std::array<wchar_t, SYSTEM_MESSAGE_CAPACITY> buffer{};
    const DWORD length =
        FormatMessageW(flags, module, code, 0, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr);

    if (length == 0) {
        return trf("error.code", code);
    }

    const std::wstring message = trim(std::wstring_view(buffer.data(), length));

    return std::format(L"{} ({})", message, code);
}

HttpSession::HttpSession(const std::wstring& userAgent, const ProxyConfig& proxy)
    : m_session(openSession(userAgent, proxy))
{
    if (m_session == nullptr) {
        throw std::runtime_error("WinHttpOpen failed");
    }

    WinHttpSetTimeouts(m_session, RESOLVE_TIMEOUT_MS, CONNECT_TIMEOUT_MS, SEND_TIMEOUT_MS, RECEIVE_TIMEOUT_MS);
    DWORD maxConnections = MAX_CONNECTIONS_PER_SERVER;
    WinHttpSetOption(m_session, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &maxConnections, sizeof(maxConnections));
    WinHttpSetOption(m_session, WINHTTP_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConnections, sizeof(maxConnections));

    // TLS 1.2 or newer; old Windows without TLS 1.3 stays on 1.2.
    DWORD protocols = MODERN_TLS;

    if (WinHttpSetOption(m_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols)) == 0) {
        protocols = MINIMUM_TLS;
        WinHttpSetOption(m_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
}

HttpSession::~HttpSession()
{
    WinHttpCloseHandle(m_session);
}

HINTERNET HttpSession::handle() const
{
    return m_session;
}

HttpRequest::HttpRequest(const HttpSession& session, RequestSpec spec)
    : m_session(session), m_spec(std::move(spec)), m_url(m_spec.url)
{}

HttpRequest::~HttpRequest()
{
    const std::scoped_lock lock(m_mutex);
    closeHandles();
}

bool HttpRequest::send()
{
    for (int hop = 0; hop <= MAX_REDIRECTS; ++hop) {
        if (!sendCurrent()) {
            return false;
        }

        const std::optional<std::wstring> next = redirectTarget();

        if (!next) {
            return true;
        }

        if (!followRedirect(*next)) {
            return false;
        }
    }

    m_lastError = tr("error.tooManyRedirects");

    return false;
}

std::optional<std::wstring> HttpRequest::redirectTarget() const
{
    const bool redirected = std::ranges::find(REDIRECT_STATUSES, m_status) != REDIRECT_STATUSES.end();
    const std::wstring location = trim(header(L"Location"));

    if (!redirected || location.empty()) {
        return std::nullopt;
    }

    return resolveUrl(m_url, location);
}

bool HttpRequest::followRedirect(const std::wstring& next)
{
    const std::optional<UrlParts> from = crackUrl(m_url);
    const std::optional<UrlParts> to = crackUrl(next);

    if (!to) {
        m_lastError = tr("error.badRedirect");
        return false;
    }

    if (from && from->secure && !to->secure) {
        m_lastError = tr("error.insecureRedirect");
        return false;
    }

    // Browser cookies and passwords are only for the site that received them.
    const std::wstring previous = m_url;
    m_spec.url = next;
    keepOnlyForOrigin(m_spec, previous);

    {
        const std::scoped_lock lock(m_mutex);
        closeHandles();
    }

    m_url = next;

    return true;
}

bool HttpRequest::sendCurrent()
{
    const std::optional<UrlParts> parts = crackUrl(m_url);

    if (!parts) {
        m_lastError = tr("error.invalidUrl");
        return false;
    }

    {
        const std::scoped_lock lock(m_mutex);

        if (m_cancelled) {
            m_lastError = tr("error.cancelled");
            return false;
        }

        m_connect = WinHttpConnect(m_session.handle(), parts->host.c_str(), parts->port, 0);

        if (m_connect == nullptr) {
            return fail("step.connect");
        }

        m_request = WinHttpOpenRequest(m_connect, L"GET", parts->pathAndQuery.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, openRequestFlags(parts->secure));

        if (m_request == nullptr) {
            return fail("step.openRequest");
        }
    }

    const HINTERNET request = currentRequest();
    DWORD noRedirects = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &noRedirects, sizeof(noRedirects));

    for (const std::wstring& header : allHeaders(m_spec)) {
        WinHttpAddRequestHeaders(request, header.c_str(), static_cast<DWORD>(header.size()), ADD_OR_REPLACE_HEADER);
    }

    if (!sendOnce(request)) {
        return false;
    }

    if (m_status != HTTP_UNAUTHORIZED || !m_spec.login || !answerAuthentication(request)) {
        return true;
    }

    return sendOnce(request);
}

bool HttpRequest::sendOnce(HINTERNET request)
{
    if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) == 0) {
        return fail("step.send");
    }

    if (WinHttpReceiveResponse(request, nullptr) == 0) {
        return fail("step.receive");
    }

    DWORD status = 0;
    DWORD size = sizeof(status);

    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) == 0) {
        return fail("step.status");
    }

    m_status = status;

    return true;
}

// The server asked for a login (401): pick the strongest scheme it accepts and send user/password.
bool HttpRequest::answerAuthentication(HINTERNET request)
{
    if (!m_spec.login) {
        return false;
    }

    const Credentials& login = *m_spec.login;
    DWORD supported = 0;
    DWORD first = 0;
    DWORD target = 0;

    if (WinHttpQueryAuthSchemes(request, &supported, &first, &target) == 0) {
        return false;
    }

    const auto scheme =
        std::ranges::find_if(AUTH_PREFERENCE, [supported](DWORD candidate) { return (supported & candidate) != 0; });

    if (scheme == AUTH_PREFERENCE.end()) {
        return false;
    }

    // Basic sends the password in clear text: HTTPS only.
    const std::optional<UrlParts> parts = crackUrl(m_url);
    const bool secure = parts && parts->secure;

    if (*scheme == WINHTTP_AUTH_SCHEME_BASIC && !secure) {
        return false;
    }

    return WinHttpSetCredentials(request, target, *scheme, login.user.c_str(), login.password.c_str(), nullptr) !=
           FALSE;
}

uint32_t HttpRequest::status() const
{
    return m_status;
}

std::wstring HttpRequest::header(const std::wstring& name) const
{
    const HINTERNET request = currentRequest();

    if (request == nullptr) {
        return {};
    }

    DWORD size = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name.c_str(), WINHTTP_NO_OUTPUT_BUFFER, &size,
                        WINHTTP_NO_HEADER_INDEX);

    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return {};
    }

    std::wstring value(size / sizeof(wchar_t), L'\0');

    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name.c_str(), value.data(), &size,
                            WINHTTP_NO_HEADER_INDEX) == 0) {
        return {};
    }

    value.resize(size / sizeof(wchar_t));

    return value;
}

std::wstring HttpRequest::finalUrl() const
{
    const HINTERNET request = currentRequest();

    if (request == nullptr) {
        return m_spec.url;
    }

    DWORD size = 0;
    WinHttpQueryOption(request, WINHTTP_OPTION_URL, nullptr, &size);

    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return m_spec.url;
    }

    std::wstring url(size / sizeof(wchar_t), L'\0');

    if (WinHttpQueryOption(request, WINHTTP_OPTION_URL, url.data(), &size) == 0) {
        return m_spec.url;
    }

    url.resize(size / sizeof(wchar_t));

    while (!url.empty() && url.back() == L'\0') {
        url.pop_back();
    }

    return url;
}

std::optional<uint32_t> HttpRequest::read(uint8_t* buffer, uint32_t capacity)
{
    const HINTERNET request = currentRequest();

    if (request == nullptr) {
        m_lastError = tr("error.cancelled");
        return std::nullopt;
    }

    DWORD received = 0;

    if (WinHttpReadData(request, buffer, capacity, &received) == 0) {
        fail("step.read");
        return std::nullopt;
    }

    return received;
}

void HttpRequest::cancel()
{
    const std::scoped_lock lock(m_mutex);
    m_cancelled = true;
    closeHandles();
}

const std::wstring& HttpRequest::lastError() const
{
    return m_lastError;
}

HINTERNET HttpRequest::currentRequest() const
{
    const std::scoped_lock lock(m_mutex);
    return m_request;
}

bool HttpRequest::fail(std::string_view stepKey)
{
    m_lastError = tr(stepKey) + L": " + describeSystemError(GetLastError());
    return false;
}

void HttpRequest::closeHandles()
{
    if (m_request != nullptr) {
        WinHttpCloseHandle(m_request);
        m_request = nullptr;
    }

    if (m_connect != nullptr) {
        WinHttpCloseHandle(m_connect);
        m_connect = nullptr;
    }
}

} // namespace dl
