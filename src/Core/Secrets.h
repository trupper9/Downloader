#ifndef DOWNLOADER_CORE_SECRETS_H
#define DOWNLOADER_CORE_SECRETS_H

#include <string>

namespace dl {

// Protects a text with Windows DPAPI (only the same user, on this machine, can open it)
// and returns it in base64 to save in a file. Empty text stays empty.
std::wstring protectSecret(const std::wstring& plain);
std::wstring unprotectSecret(const std::wstring& protectedBase64);

}  // namespace dl

#endif  // DOWNLOADER_CORE_SECRETS_H
