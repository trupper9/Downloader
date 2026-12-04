#include "Paths.h"

#include "PartFile.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace dl {

namespace {

constexpr wchar_t DATA_FOLDER[] = L"Downloader";
constexpr wchar_t SETTINGS_FILE[] = L"settings.txt";
constexpr wchar_t LIST_FILE[] = L"downloads.txt";
constexpr wchar_t DATA_DIRECTORY_VARIABLE[] = L"DOWNLOADER_DATA_DIR";

std::wstring knownFolder(const KNOWNFOLDERID& folder)
{
    wchar_t* path = nullptr;

    if (FAILED(SHGetKnownFolderPath(folder, KF_FLAG_DEFAULT, nullptr, &path))) {
        CoTaskMemFree(path);

        return {};
    }

    std::wstring result(path);
    CoTaskMemFree(path);

    return result;
}

}  // namespace

std::wstring defaultDownloadsDirectory()
{
    return knownFolder(FOLDERID_Downloads);
}

std::wstring defaultDataDirectory()
{
    // DOWNLOADER_DATA_DIR troca a pasta de dados: os testes abrem o app sem mexer na lista real.
    wchar_t custom[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(DATA_DIRECTORY_VARIABLE, custom, MAX_PATH);

    if (length > 0 && length < MAX_PATH) {
        return std::wstring(custom, length);
    }

    return joinPath(knownFolder(FOLDERID_LocalAppData), DATA_FOLDER);
}

std::wstring settingsFilePath()
{
    return joinPath(defaultDataDirectory(), SETTINGS_FILE);
}

std::wstring downloadListPath()
{
    return joinPath(defaultDataDirectory(), LIST_FILE);
}

}  // namespace dl
