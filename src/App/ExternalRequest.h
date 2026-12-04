#ifndef DOWNLOADER_APP_EXTERNAL_REQUEST_H
#define DOWNLOADER_APP_EXTERNAL_REQUEST_H

#include "DownloadManager.h"

#include <optional>
#include <string>

namespace Downloader {

// Pedido que chega de fora da janela: linha de comando, segunda instância ou extensão.
// Formato JSON: {"action":"add","url":"...","fileName":"...","referrer":"...",
//               "cookies":"...","userAgent":"..."}, {"action":"show"} ou {"action":"tray"}
struct ExternalRequest {
    std::optional<dl::NewDownload> download;
    bool showWindow = false;
};

// Argumento com que o host da extensão abre o app: começa escondido na bandeja.
constexpr std::wstring_view TRAY_ARGUMENT = L"--tray";
bool startsInTray();

// Build de desenvolvimento (sem o Setup): registra ou remove o host da extensão e sai.
constexpr std::wstring_view REGISTER_BROWSER_ARGUMENT = L"--register-browser";
constexpr std::wstring_view UNREGISTER_BROWSER_ARGUMENT = L"--unregister-browser";
bool hasArgument(std::wstring_view argument);

std::string commandLineRequest();
std::optional<ExternalRequest> parseExternalRequest(const std::string& message);
bool isWebUrl(const std::wstring& text);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_EXTERNAL_REQUEST_H
