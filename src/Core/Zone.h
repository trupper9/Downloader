#ifndef DOWNLOADER_CORE_ZONE_H
#define DOWNLOADER_CORE_ZONE_H

#include <string>
#include <vector>

namespace dl {

// Zone.Identifier text ("mark of the web", Internet zone) of a file downloaded from `url`.
// Without the user/password of the URLs and without control characters.
std::string zoneIdentifierFor(const std::wstring& url, const std::wstring& referrer);

// Writes the mark on the file (NTFS stream :Zone.Identifier), as browsers do: when a
// downloaded program is opened, Windows and SmartScreen warn that it came from the internet.
// On a drive without NTFS (FAT, network) there is nowhere to write it and it returns false.
bool markFromInternet(const std::wstring& path, const std::wstring& url, const std::wstring& referrer);

// Value of the Referer header kept as "Name: value", or empty.
std::wstring referrerOf(const std::vector<std::wstring>& headers);

}  // namespace dl

#endif  // DOWNLOADER_CORE_ZONE_H
