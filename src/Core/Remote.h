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

// O que o servidor diz sobre o arquivo antes de baixar.
struct RemoteFile {
    std::wstring finalUrl;  // depois dos redirecionamentos
    std::optional<uint64_t> totalSize;
    bool rangeable = false;  // aceita Range, ou seja, dá para segmentar e retomar
    std::wstring etag;
    std::wstring lastModified;
    std::wstring suggestedName;
};

struct ProbeResult {
    std::optional<RemoteFile> file;
    std::wstring error;
    bool permanent = false;  // erro que não adianta repetir (404, 403...)
};

// Pedir só o primeiro byte revela se o servidor aceita Range e qual o tamanho total.
RequestSpec probeRequest(const std::wstring& url, const std::vector<std::wstring>& headers);

// Interpreta a resposta de probeRequest. Use depois de send() com sucesso.
ProbeResult describeProbeResponse(const HttpRequest& http, const std::wstring& originalUrl);

// Sonda completa e síncrona (para a janela de captura mostrar nome e tamanho).
ProbeResult probeRemote(const HttpSession& session, const std::wstring& url, const std::vector<std::wstring>& headers);

std::wstring httpError(uint32_t status);
bool isPermanentHttpError(uint32_t status);
std::optional<uint64_t> firstByteFromContentRange(const std::wstring& header);

}  // namespace dl

#endif  // DOWNLOADER_CORE_REMOTE_H
