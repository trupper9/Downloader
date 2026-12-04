#include "pch.h"

#include "Shell.h"

#include "ExternalRequest.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

namespace Downloader {

namespace {

constexpr wchar_t RUN_KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t RUN_VALUE[] = L"Downloader";

}  // namespace

std::wstring executablePath()
{
    std::wstring path(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(length);

    return path;
}

std::wstring executableDirectory()
{
    const std::wstring path = executablePath();

    return path.substr(0, path.find_last_of(L"\\/"));
}

void openWithShell(const std::wstring& target)
{
    ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void showInExplorer(const std::wstring& filePath)
{
    const std::wstring arguments = L"/select,\"" + filePath + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
}

void setStartWithWindows(bool enabled)
{
    HKEY key = nullptr;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return;
    }

    if (!enabled) {
        RegDeleteValueW(key, RUN_VALUE);
        RegCloseKey(key);

        return;
    }

    const std::wstring command = L"\"" + executablePath() + L"\" " + std::wstring(TRAY_ARGUMENT);
    RegSetValueExW(key, RUN_VALUE, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                   static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

std::wstring clipboardText()
{
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(nullptr)) {
        return {};
    }

    std::wstring text;
    const HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const auto* chars = static_cast<const wchar_t*>(GlobalLock(data));

    if (chars != nullptr) {
        text = chars;
        GlobalUnlock(data);
    }

    CloseClipboard();

    return text;
}

}  // namespace Downloader
