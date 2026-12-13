#ifndef DOWNLOADER_APP_SHELL_H
#define DOWNLOADER_APP_SHELL_H

#include <optional>
#include <string>

namespace Downloader {

// Windows integration: opening files, Explorer, startup and clipboard.
void openWithShell(const std::wstring& target);
// Opens a web link in the default browser.
void openInBrowser(const std::wstring& url);
std::wstring executablePath();
std::wstring executableDirectory();
void showInExplorer(const std::wstring& filePath);

// "Start with Windows": an entry in HKCU\...\Run pointing to the exe with --tray.
void setStartWithWindows(bool enabled);

// Current clipboard text (empty if there is no text).
std::wstring clipboardText();

} // namespace Downloader

#endif // DOWNLOADER_APP_SHELL_H
