#ifndef DOWNLOADER_CORE_PATHS_H
#define DOWNLOADER_CORE_PATHS_H

#include <string>

namespace dl {

std::wstring defaultDownloadsDirectory();  // pasta Downloads do usuário
std::wstring defaultDataDirectory();       // %LOCALAPPDATA%\Downloader
std::wstring settingsFilePath();           // settings.txt dentro da pasta de dados
std::wstring downloadListPath();           // downloads.txt dentro da pasta de dados

}  // namespace dl

#endif  // DOWNLOADER_CORE_PATHS_H
