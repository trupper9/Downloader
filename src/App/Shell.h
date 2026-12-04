#ifndef DOWNLOADER_APP_SHELL_H
#define DOWNLOADER_APP_SHELL_H

#include <optional>
#include <string>

namespace Downloader {

// Integração com o Windows: abrir arquivos, Explorer, inicialização e área de transferência.
void openWithShell(const std::wstring& target);
std::wstring executablePath();
std::wstring executableDirectory();
void showInExplorer(const std::wstring& filePath);

// "Iniciar com o Windows": entrada em HKCU\...\Run apontando para o exe com --tray.
void setStartWithWindows(bool enabled);

// Texto atual da área de transferência (vazio se não houver texto).
std::wstring clipboardText();

}  // namespace Downloader

#endif  // DOWNLOADER_APP_SHELL_H
