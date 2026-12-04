#include "Http.h"

#include "Text.h"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>

#pragma comment(lib, "winhttp.lib")

namespace dl {

namespace {

constexpr int RESOLVE_TIMEOUT_MS = 15000;
constexpr int CONNECT_TIMEOUT_MS = 15000;
constexpr int SEND_TIMEOUT_MS = 30000;
constexpr int RECEIVE_TIMEOUT_MS = 30000;
constexpr DWORD MAX_CONNECTIONS_PER_SERVER = 64;
constexpr DWORD ADD_OR_REPLACE_HEADER = WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE;

struct UrlParts {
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
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components)) {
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
    std::vector<std::wstring> headers = spec.headers;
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

struct AccessType {
    ProxyConfig::Kind kind;
    DWORD access;
};

constexpr std::array<AccessType, 3> ACCESS_TYPES = {{
    {ProxyConfig::Kind::System, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY},
    {ProxyConfig::Kind::Direct, WINHTTP_ACCESS_TYPE_NO_PROXY},
    {ProxyConfig::Kind::Named, WINHTTP_ACCESS_TYPE_NAMED_PROXY},
}};

HINTERNET openSession(const std::wstring& userAgent, const ProxyConfig& proxy)
{
    const auto type = std::find_if(ACCESS_TYPES.begin(), ACCESS_TYPES.end(),
                                   [&proxy](const AccessType& entry) { return entry.kind == proxy.kind; });
    if (type->kind != ProxyConfig::Kind::Named || proxy.server.empty()) {
        return WinHttpOpen(userAgent.c_str(), type->access, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    return WinHttpOpen(userAgent.c_str(), WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.server.c_str(), L"<local>", 0);
}

// Do esquema mais forte para o mais fraco: o primeiro que o servidor aceitar é usado.
constexpr std::array<DWORD, 4> AUTH_PREFERENCE = {
    WINHTTP_AUTH_SCHEME_NEGOTIATE, WINHTTP_AUTH_SCHEME_NTLM, WINHTTP_AUTH_SCHEME_DIGEST, WINHTTP_AUTH_SCHEME_BASIC};

}  // namespace

std::wstring describeSystemError(DWORD code)
{
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    HMODULE module = nullptr;
    if (code >= WINHTTP_ERROR_BASE && code <= WINHTTP_ERROR_LAST) {
        module = GetModuleHandleW(L"winhttp.dll");
        flags |= FORMAT_MESSAGE_FROM_HMODULE;
    }
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(flags, module, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    if (length == 0) {
        return std::format(L"erro {}", code);
    }
    const std::wstring message = trim(std::wstring_view(buffer, length));
    LocalFree(buffer);
    return std::format(L"{} ({})", message, code);
}

HttpSession::HttpSession(const std::wstring& userAgent, const ProxyConfig& proxy)
{
    m_session = openSession(userAgent, proxy);
    if (m_session == nullptr) {
        throw std::runtime_error("WinHttpOpen falhou");
    }
    WinHttpSetTimeouts(m_session, RESOLVE_TIMEOUT_MS, CONNECT_TIMEOUT_MS, SEND_TIMEOUT_MS, RECEIVE_TIMEOUT_MS);
    DWORD maxConnections = MAX_CONNECTIONS_PER_SERVER;
    WinHttpSetOption(m_session, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &maxConnections, sizeof(maxConnections));
    WinHttpSetOption(m_session, WINHTTP_OPTION_MAX_CONNS_PER_1_0_SERVER, &maxConnections, sizeof(maxConnections));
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
    : m_session(session), m_spec(std::move(spec))
{
}

HttpRequest::~HttpRequest()
{
    const std::lock_guard lock(m_mutex);
    closeHandles();
}

bool HttpRequest::send()
{
    const std::optional<UrlParts> parts = crackUrl(m_spec.url);
    if (!parts) {
        m_lastError = L"URL inválida";
        return false;
    }
    {
        const std::lock_guard lock(m_mutex);
        if (m_cancelled) {
            m_lastError = L"cancelado";
            return false;
        }
        m_connect = WinHttpConnect(m_session.handle(), parts->host.c_str(), parts->port, 0);
        if (m_connect == nullptr) {
            return fail(L"conectar");
        }
        m_request = WinHttpOpenRequest(m_connect, L"GET", parts->pathAndQuery.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, openRequestFlags(parts->secure));
        if (m_request == nullptr) {
            return fail(L"abrir requisição");
        }
    }
    const HINTERNET request = currentRequest();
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
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        return fail(L"enviar");
    }
    if (!WinHttpReceiveResponse(request, nullptr)) {
        return fail(L"receber resposta");
    }
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
        return fail(L"ler status");
    }
    m_status = status;
    return true;
}

// O servidor pediu login (401): escolhe o esquema mais forte que ele aceita e entrega usuário/senha.
bool HttpRequest::answerAuthentication(HINTERNET request)
{
    DWORD supported = 0;
    DWORD first = 0;
    DWORD target = 0;
    if (!WinHttpQueryAuthSchemes(request, &supported, &first, &target)) {
        return false;
    }
    const auto scheme = std::find_if(AUTH_PREFERENCE.begin(), AUTH_PREFERENCE.end(),
                                     [supported](DWORD candidate) { return (supported & candidate) != 0; });
    if (scheme == AUTH_PREFERENCE.end()) {
        return false;
    }
    return WinHttpSetCredentials(request, target, *scheme, m_spec.login->user.c_str(), m_spec.login->password.c_str(),
                                 nullptr) != FALSE;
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
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name.c_str(), value.data(), &size,
                             WINHTTP_NO_HEADER_INDEX)) {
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
    if (!WinHttpQueryOption(request, WINHTTP_OPTION_URL, url.data(), &size)) {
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
        m_lastError = L"cancelado";
        return std::nullopt;
    }
    DWORD received = 0;
    if (!WinHttpReadData(request, buffer, capacity, &received)) {
        fail(L"ler dados");
        return std::nullopt;
    }
    return received;
}

void HttpRequest::cancel()
{
    const std::lock_guard lock(m_mutex);
    m_cancelled = true;
    closeHandles();
}

const std::wstring& HttpRequest::lastError() const
{
    return m_lastError;
}

HINTERNET HttpRequest::currentRequest() const
{
    const std::lock_guard lock(m_mutex);
    return m_request;
}

bool HttpRequest::fail(const wchar_t* step)
{
    m_lastError = std::wstring(step) + L": " + describeSystemError(GetLastError());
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

}  // namespace dl
