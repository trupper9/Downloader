#include "UpdateAttempt.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

#include "Text.h"

namespace dl {

namespace {

// A version is a short text ("1.2.3"); a bigger file is not ours and is not read into memory.
constexpr std::uintmax_t MAX_ATTEMPT_BYTES = 64;

} // namespace

bool rememberUpdateAttempt(const std::wstring& path, const std::wstring& version)
{
    const std::filesystem::path file(path);
    std::error_code ignored;
    std::filesystem::create_directories(file.parent_path(), ignored);
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream << toUtf8(version);

    return static_cast<bool>(stream);
}

std::wstring lastUpdateAttempt(const std::wstring& path)
{
    const std::filesystem::path file(path);
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(file, error);

    if (error || size > MAX_ATTEMPT_BYTES) {
        return {};
    }

    std::ifstream stream(file, std::ios::binary);
    const std::string content{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};

    return trim(fromUtf8(content));
}

void forgetUpdateAttempt(const std::wstring& path)
{
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::path(path), ignored);
}

bool isRepeatedUpdateOffer(const std::wstring& attemptedVersion, const std::wstring& offeredVersion)
{
    return !attemptedVersion.empty() && attemptedVersion == offeredVersion;
}

} // namespace dl
