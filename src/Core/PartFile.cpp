#include "PartFile.h"

#include "Http.h"
#include "Localization.h"

#include <winioctl.h>

namespace dl {

namespace {

constexpr uint64_t LOW_DWORD_MASK = 0xFFFFFFFFULL;
constexpr int DWORD_BITS = 32;

}  // namespace

PartFile::~PartFile()
{
    close();
}

bool PartFile::create(const std::wstring& path, uint64_t size)
{
    if (!open(path, CREATE_ALWAYS)) {
        return false;
    }

    // FAT/exFAT volumes do not support sparse files; then the file stays a normal one.
    DWORD returned = 0;
    DeviceIoControl(m_file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr);

    LARGE_INTEGER end{};
    end.QuadPart = static_cast<LONGLONG>(size);

    if (!SetFilePointerEx(m_file, end, nullptr, FILE_BEGIN) || !SetEndOfFile(m_file)) {
        return fail("step.reserve");
    }

    return true;
}

bool PartFile::openExisting(const std::wstring& path)
{
    return open(path, OPEN_EXISTING);
}

bool PartFile::writeAt(uint64_t offset, const uint8_t* data, uint64_t length)
{
    uint64_t written = 0;

    while (written < length) {
        OVERLAPPED position{};
        const uint64_t target = offset + written;
        position.Offset = static_cast<DWORD>(target & LOW_DWORD_MASK);
        position.OffsetHigh = static_cast<DWORD>(target >> DWORD_BITS);
        const DWORD chunk = static_cast<DWORD>(length - written);
        DWORD done = 0;

        if (!WriteFile(m_file, data + written, chunk, &done, &position)) {
            return fail("step.write");
        }

        written += done;
    }

    return true;
}

bool PartFile::flush()
{
    if (!FlushFileBuffers(m_file)) {
        return fail("step.flush");
    }

    return true;
}

bool PartFile::truncate()
{
    LARGE_INTEGER start{};

    if (!SetFilePointerEx(m_file, start, nullptr, FILE_BEGIN) || !SetEndOfFile(m_file)) {
        return fail("step.truncate");
    }

    return true;
}

void PartFile::close()
{
    if (m_file == INVALID_HANDLE_VALUE) {
        return;
    }

    CloseHandle(m_file);
    m_file = INVALID_HANDLE_VALUE;
}

bool PartFile::isOpen() const
{
    return m_file != INVALID_HANDLE_VALUE;
}

std::wstring PartFile::lastError() const
{
    const std::lock_guard lock(m_errorMutex);
    return m_lastError;
}

bool PartFile::open(const std::wstring& path, DWORD disposition)
{
    close();
    m_file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, disposition,
                         FILE_ATTRIBUTE_NORMAL, nullptr);

    if (m_file == INVALID_HANDLE_VALUE) {
        return fail("step.openFile");
    }

    return true;
}

bool PartFile::fail(std::string_view stepKey)
{
    const DWORD code = GetLastError();
    const std::lock_guard lock(m_errorMutex);
    m_lastError = tr(stepKey) + L": " + describeSystemError(code);

    return false;
}

uint64_t freeDiskSpace(const std::wstring& directory)
{
    ULARGE_INTEGER available{};

    if (!GetDiskFreeSpaceExW(directory.c_str(), &available, nullptr, nullptr)) {
        return 0;
    }

    return available.QuadPart;
}

bool fileExists(const std::wstring& path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring joinPath(const std::wstring& directory, const std::wstring& fileName)
{
    if (directory.empty() || directory.back() == L'\\' || directory.back() == L'/') {
        return directory + fileName;
    }

    return directory + L"\\" + fileName;
}

}  // namespace dl
