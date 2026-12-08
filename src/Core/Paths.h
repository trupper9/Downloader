#ifndef DOWNLOADER_CORE_PATHS_H
#define DOWNLOADER_CORE_PATHS_H

#include <string>
#include <string_view>

namespace dl {

// The only origin allowed to talk to the host: our extension (the fixed ID comes from the public key in
// its manifest.json). It goes in "allowed_origins" of the registration and the host checks it again.
constexpr std::wstring_view EXTENSION_ORIGIN = L"chrome-extension://mfeciionjbclfpmmcmofhgpgapegicoc/";

std::wstring defaultDownloadsDirectory(); // the user's Downloads folder
std::wstring defaultDataDirectory();      // %LOCALAPPDATA%\Downloader
std::wstring settingsFilePath();          // settings.txt inside the data folder
std::wstring downloadListPath();          // downloads.txt inside the data folder
std::wstring updateAttemptPath();         // update-attempt.txt inside the data folder

// Moves the working folder of this process to the Windows system folder. A program keeps its working
// folder open, and so does every program it starts: left in the install folder, that folder could not
// be swapped by an update while any of them was still running.
void leaveStartFolder();

} // namespace dl

#endif // DOWNLOADER_CORE_PATHS_H
