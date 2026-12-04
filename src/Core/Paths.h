#ifndef DOWNLOADER_CORE_PATHS_H
#define DOWNLOADER_CORE_PATHS_H

#include <string>
#include <string_view>

namespace dl {

// Única origem que pode falar com o host: a nossa extensão (o ID fixo vem da chave pública no
// manifest.json dela). Vai no "allowed_origins" do registro e o host confere de novo.
constexpr std::wstring_view EXTENSION_ORIGIN = L"chrome-extension://mfeciionjbclfpmmcmofhgpgapegicoc/";

std::wstring defaultDownloadsDirectory();  // pasta Downloads do usuário
std::wstring defaultDataDirectory();       // %LOCALAPPDATA%\Downloader
std::wstring settingsFilePath();           // settings.txt dentro da pasta de dados
std::wstring downloadListPath();           // downloads.txt dentro da pasta de dados

}  // namespace dl

#endif  // DOWNLOADER_CORE_PATHS_H
