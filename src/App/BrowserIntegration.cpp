#include "pch.h"

#include "BrowserIntegration.h"

#include "PartFile.h"
#include "Shell.h"
#include "Text.h"

#include <array>
#include <fstream>

#pragma comment(lib, "advapi32.lib")

namespace Downloader {

namespace {

constexpr wchar_t HOST_NAME[] = L"com.downloader.host";
constexpr wchar_t HOST_EXECUTABLE[] = L"DownloaderHost.exe";
// ID fixo da extensão: vem da chave pública no manifest.json dela.
constexpr wchar_t EXTENSION_ID[] = L"mfeciionjbclfpmmcmofhgpgapegicoc";

constexpr std::array<std::wstring_view, 2> BROWSER_KEYS = {
    L"Software\\Google\\Chrome\\NativeMessagingHosts\\",
    L"Software\\Microsoft\\Edge\\NativeMessagingHosts\\",
};

std::string jsonEscaped(const std::wstring& text)
{
    std::string escaped;
    for (const char c : dl::toUtf8(text)) {
        if (c == '"' || c == '\\') {
            escaped += '\\';
        }
        escaped += c;
    }
    return escaped;
}

std::wstring manifestPath()
{
    return dl::joinPath(executableDirectory(), std::wstring(HOST_NAME) + L".json");
}

bool writeManifest()
{
    const std::wstring hostPath = dl::joinPath(executableDirectory(), HOST_EXECUTABLE);
    std::ofstream file(manifestPath(), std::ios::binary | std::ios::trunc);
    file << "{\n"
         << "  \"name\": \"" << dl::toUtf8(HOST_NAME) << "\",\n"
         << "  \"description\": \"Ponte entre a extensão e o Downloader\",\n"
         << "  \"path\": \"" << jsonEscaped(hostPath) << "\",\n"
         << "  \"type\": \"stdio\",\n"
         << "  \"allowed_origins\": [\"chrome-extension://" << dl::toUtf8(EXTENSION_ID) << "/\"]\n"
         << "}\n";
    return static_cast<bool>(file);
}

}  // namespace

void registerBrowserHost()
{
    if (!writeManifest()) {
        return;
    }
    const std::wstring manifest = manifestPath();
    const auto bytes = static_cast<DWORD>((manifest.size() + 1) * sizeof(wchar_t));
    for (const std::wstring_view key : BROWSER_KEYS) {
        const std::wstring path = std::wstring(key) + HOST_NAME;
        RegSetKeyValueW(HKEY_CURRENT_USER, path.c_str(), nullptr, REG_SZ, manifest.c_str(), bytes);
    }
}

void unregisterBrowserHost()
{
    for (const std::wstring_view key : BROWSER_KEYS) {
        const std::wstring path = std::wstring(key) + HOST_NAME;
        RegDeleteKeyW(HKEY_CURRENT_USER, path.c_str());
    }
    DeleteFileW(manifestPath().c_str());
}

}  // namespace Downloader
