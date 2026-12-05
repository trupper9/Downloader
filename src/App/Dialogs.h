#ifndef DOWNLOADER_APP_DIALOGS_H
#define DOWNLOADER_APP_DIALOGS_H

#include <optional>
#include <string>

namespace Downloader {

// Native Windows dialogs (modal to the `owner` window).
std::optional<std::wstring> pickFolder(HWND owner, const std::wstring& initialFolder);
std::optional<std::wstring> pickSaveFile(HWND owner, const std::wstring& initialPath);
std::optional<std::wstring> pickOpenFile(HWND owner, const std::wstring& initialPath, const wchar_t* filterName,
                                         const wchar_t* filterPattern);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_DIALOGS_H
