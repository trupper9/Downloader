#ifndef DOWNLOADER_APP_EXTERNAL_REQUEST_H
#define DOWNLOADER_APP_EXTERNAL_REQUEST_H

#include <optional>
#include <string>

#include "DownloadManager.h"

namespace Downloader {

// A request that comes from outside the window: command line, second instance or extension.
// JSON format: {"action":"add","url":"...","fileName":"...","referrer":"...",
//               "cookies":"...","userAgent":"...","media":"hls|dash|site","title":"..."}, {"action":"show"} or
//               {"action":"tray"}
struct ExternalRequest
{
    std::optional<dl::NewDownload> download;
    bool showWindow = false;
};

// Argument the extension host uses to open the app: it starts hidden in the tray.
constexpr std::wstring_view TRAY_ARGUMENT = L"--tray";
bool startsInTray();

// Development build (without Setup): registers or removes the extension host and exits.
constexpr std::wstring_view REGISTER_BROWSER_ARGUMENT = L"--register-browser";
constexpr std::wstring_view UNREGISTER_BROWSER_ARGUMENT = L"--unregister-browser";
bool hasArgument(std::wstring_view argument);

std::string commandLineRequest();
std::optional<ExternalRequest> parseExternalRequest(const std::string& message);
bool isWebUrl(const std::wstring& text);

} // namespace Downloader

#endif // DOWNLOADER_APP_EXTERNAL_REQUEST_H
