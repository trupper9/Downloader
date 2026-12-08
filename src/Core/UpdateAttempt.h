#ifndef DOWNLOADER_CORE_UPDATE_ATTEMPT_H
#define DOWNLOADER_CORE_UPDATE_ATTEMPT_H

#include <string>

namespace dl {

// The version the app tried to install, written right before it exits for the swap. The file outlives
// the restart: when the same version is offered again, the swap did not happen.
bool rememberUpdateAttempt(const std::wstring& path, const std::wstring& version);
std::wstring lastUpdateAttempt(const std::wstring& path); // empty when there was none
void forgetUpdateAttempt(const std::wstring& path);

// True when the offered version is the one an earlier run already tried to install and could not.
bool isRepeatedUpdateOffer(const std::wstring& attemptedVersion, const std::wstring& offeredVersion);

} // namespace dl

#endif // DOWNLOADER_CORE_UPDATE_ATTEMPT_H
