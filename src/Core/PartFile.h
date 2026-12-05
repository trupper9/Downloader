#ifndef DOWNLOADER_CORE_PART_FILE_H
#define DOWNLOADER_CORE_PART_FILE_H

#include <windows.h>

#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <string_view>

namespace dl {

// Partial file (.dlpart) with positional writes that are safe across threads.
// It is sparse so writing in the middle of a big file does not make NTFS
// fill everything before it with zeros (that stalls the disk on files of many GB).
class PartFile {
public:
    PartFile() = default;
    ~PartFile();
    PartFile(const PartFile&) = delete;
    PartFile& operator=(const PartFile&) = delete;

    bool create(const std::wstring& path, uint64_t size);  // erases the previous content
    bool openExisting(const std::wstring& path);
    bool writeAt(uint64_t offset, std::span<const uint8_t> data);
    bool flush();
    bool truncate();
    void close();
    bool isOpen() const;
    std::wstring lastError() const;

private:
    bool open(const std::wstring& path, DWORD disposition);
    bool fail(std::string_view stepKey);  // key of the step in Localization

    HANDLE m_file = INVALID_HANDLE_VALUE;
    mutable std::mutex m_errorMutex;  // several connections write at the same time
    std::wstring m_lastError;
};

// Free space on the volume of `directory`, or 0 if it cannot be read.
uint64_t freeDiskSpace(const std::wstring& directory);
bool fileExists(const std::wstring& path);
std::wstring joinPath(const std::wstring& directory, const std::wstring& fileName);

// "name.ext" -> "name (1).ext", "name (2).ext"... until a name that `isTaken` rejects.
template <typename Predicate>
std::wstring uniqueFileName(const std::wstring& fileName, Predicate isTaken);

}  // namespace dl

#include "PartFile.inl"

#endif  // DOWNLOADER_CORE_PART_FILE_H
