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

// Proxy da sessão: o do Windows, nenhum, ou um servidor próprio ("http=h:p;https=h:p" ou "socks=h:p").
struct ProxyConfig {
    enum class Kind { System, Direct, Named };
    Kind kind = Kind::System;
    std::wstring server;
};

struct Credentials {
    std::wstring user;
    std::wstring password;
};

// Sessão WinHTTP compartilhada. É ela que guarda o pool de conexões keep-alive, então
// requisições seguidas ao mesmo servidor reaproveitam o socket (e o handshake TLS).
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
    std::optional<uint64_t> last;  // inclusivo; vazio significa "até o fim"
};

struct RequestSpec {
    std::wstring url;
    std::vector<std::wstring> headers;  // "Nome: valor"
    std::optional<ByteRange> range;
    std::wstring ifRange;
    std::optional<Credentials> login;  // usado se o servidor pedir autenticação (401)
};

// Uma requisição GET síncrona. cancel() pode ser chamado de outra thread para
// interromper um send()/read() bloqueado.
// Redirecionamentos são seguidos aqui (não pelo WinHTTP): trocar de origem descarta Cookie,
// Authorization e o login do site, e HTTPS nunca cai para HTTP.
class HttpRequest {
public:
    HttpRequest(const HttpSession& session, RequestSpec spec);
    ~HttpRequest();
    HttpRequest(const HttpRequest&) = delete;
    HttpRequest& operator=(const HttpRequest&) = delete;

    // Envia e recebe os cabeçalhos da resposta. Retorna false em erro (ver lastError()).
    bool send();
    uint32_t status() const;
    std::wstring header(const std::wstring& name) const;
    std::wstring finalUrl() const;

    // Bytes lidos; 0 = fim do corpo; std::nullopt = erro ou cancelamento.
    std::optional<uint32_t> read(uint8_t* buffer, uint32_t capacity);

    void cancel();
    const std::wstring& lastError() const;

private:
    HINTERNET currentRequest() const;
    bool fail(std::string_view stepKey);  // chave do passo em Localization
    bool sendCurrent();
    bool sendOnce(HINTERNET request);
    bool answerAuthentication(HINTERNET request);
    std::optional<std::wstring> redirectTarget() const;
    bool followRedirect(const std::wstring& next);
    void closeHandles();

    const HttpSession& m_session;
    RequestSpec m_spec;
    std::wstring m_url;  // muda a cada redirecionamento seguido
    mutable std::mutex m_mutex;
    HINTERNET m_connect = nullptr;
    HINTERNET m_request = nullptr;
    bool m_cancelled = false;
    uint32_t m_status = 0;
    std::wstring m_lastError;
};

std::wstring describeSystemError(DWORD code);

// Se spec.url não é da mesma origem que `originalUrl`, tira Cookie, Authorization e o login.
void keepOnlyForOrigin(RequestSpec& spec, const std::wstring& originalUrl);

}  // namespace dl

#endif  // DOWNLOADER_CORE_HTTP_H
