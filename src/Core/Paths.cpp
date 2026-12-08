#include "Paths.h"

#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>

#include "Environment.h"
#include "PartFile.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace dl {

namespace {

constexpr std::wstring_view DATA_FOLDER = L"Downloader";
constexpr std::wstring_view SETTINGS_FILE = L"settings.txt";
constexpr std::wstring_view LIST_FILE = L"downloads.txt";
constexpr std::wstring_view UPDATE_ATTEMPT_FILE = L"update-attempt.txt";
constexpr std::wstring_view DATA_DIRECTORY_VARIABLE = L"DOWNLOADER_DATA_DIR";
constexpr std::wstring_view TEST_DOWNLOADS_FOLDER = L"Downloads";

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

// DOWNLOADER_DATA_DIR isolates the app for tests: the list, options and downloads stay
// in that folder, without touching the data or the Downloads folder of whoever runs it.
std::wstring testDataDirectory()
{
    return environmentValue(std::wstring(DATA_DIRECTORY_VARIABLE));
}

} // namespace

std::wstring defaultDownloadsDirectory()
{
    const std::wstring test = testDataDirectory();

    if (!test.empty()) {
        return joinPath(test, std::wstring(TEST_DOWNLOADS_FOLDER));
    }

    return knownFolder(FOLDERID_Downloads);
}

std::wstring defaultDataDirectory()
{
    std::wstring test = testDataDirectory();

    if (!test.empty()) {
        return test;
    }

    return joinPath(knownFolder(FOLDERID_LocalAppData), std::wstring(DATA_FOLDER));
}

std::wstring settingsFilePath()
{
    return joinPath(defaultDataDirectory(), std::wstring(SETTINGS_FILE));
}

std::wstring downloadListPath()
{
    return joinPath(defaultDataDirectory(), std::wstring(LIST_FILE));
}

std::wstring updateAttemptPath()
{
    return joinPath(defaultDataDirectory(), std::wstring(UPDATE_ATTEMPT_FILE));
}

void leaveStartFolder()
{
    std::wstring folder(MAX_PATH, L'\0');
    const UINT length = GetSystemDirectoryW(folder.data(), static_cast<UINT>(folder.size()));

    if (length == 0 || length >= folder.size()) {
        return;
    }

    folder.resize(length);
    SetCurrentDirectoryW(folder.c_str());
}

} // namespace dl
