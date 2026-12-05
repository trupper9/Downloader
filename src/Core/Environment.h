#ifndef DOWNLOADER_CORE_ENVIRONMENT_H
#define DOWNLOADER_CORE_ENVIRONMENT_H

#include <string>

namespace dl {

// Value of an environment variable of this process, or empty when it is not set.
std::wstring environmentValue(const std::wstring& name);

// True when the variable is set to exactly "1" (the switches tests and tools use).
bool isEnvironmentSwitchOn(const std::wstring& name);

}  // namespace dl

#endif  // DOWNLOADER_CORE_ENVIRONMENT_H
