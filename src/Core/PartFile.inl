#include <format>

namespace dl {

template <typename Predicate>
std::wstring uniqueFileName(const std::wstring& fileName, Predicate isTaken)
{
    if (!isTaken(fileName)) {
        return fileName;
    }

    size_t dot = fileName.rfind(L'.');

    if (dot == std::wstring::npos || dot == 0) {
        dot = fileName.size();
    }

    const std::wstring stem = fileName.substr(0, dot);
    const std::wstring extension = fileName.substr(dot);

    for (int attempt = 1;; ++attempt) {
        std::wstring candidate = std::format(L"{} ({}){}", stem, attempt, extension);

        if (!isTaken(candidate)) {
            return candidate;
        }
    }
}

}  // namespace dl
