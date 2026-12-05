#include "PartFile.h"

#include "Http.h"
#include "Localization.h"

#include <winioctl.h>

#include <bit>

namespace dl {

namespace {

constexpr uint64_t LOW_DWORD_MASK = 0xFFFFFFFFULL;
constexpr int DWORD_BITS = 32;

// Same layout as OVERLAPPED, whose file offset sits inside a union. Filling this plain struct and
// copying it with std::bit_cast sets the offset without touching the union.
struct OverlappedFields {
    ULONG_PTR internal = 0;
    ULONG_PTR internalHigh = 0;
    DWORD offset = 0;
    DWORD offsetHigh = 0;
    HANDLE event = nullptr;
};

static_assert(sizeof(OverlappedFields) == sizeof(OVERLAPPED));

OVERLAPPED overlappedAt(uint64_t offset)
{
    const OverlappedFields fields{.offset = static_cast<DWORD>(offset & LOW_DWORD_MASK),
                                  .offsetHigh = static_cast<DWORD>(offset >> DWORD_BITS)};

    return std::bit_cast<OVERLAPPED>(fields);
}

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

    if ((SetFilePointerEx(m_file, end, nullptr, FILE_BEGIN) == 0) || (SetEndOfFile(m_file) == 0)) {
        return fail("step.reserve");
    }

    return true;
}

bool PartFile::openExisting(const std::wstring& path)
{
    return open(path, OPEN_EXISTING);
}

bool PartFile::writeAt(uint64_t offset, std::span<const uint8_t> data)
{
    uint64_t written = 0;

    while (written < data.size()) {
        OVERLAPPED position = overlappedAt(offset + written);
        const std::span<const uint8_t> rest = data.subspan(written);
        const auto chunk = static_cast<DWORD>(rest.size());
        DWORD done = 0;

        if (WriteFile(m_file, rest.data(), chunk, &done, &position) == 0) {
            return fail("step.write");
        }

        written += done;
    }

    return true;
}

bool PartFile::flush()
{
    if (FlushFileBuffers(m_file) == 0) {
        return fail("step.flush");
    }

    return true;
}

bool PartFile::truncate()
{
    LARGE_INTEGER const start{};

    if ((SetFilePointerEx(m_file, start, nullptr, FILE_BEGIN) == 0) || (SetEndOfFile(m_file) == 0)) {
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
    const std::scoped_lock lock(m_errorMutex);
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
    const std::scoped_lock lock(m_errorMutex);
    m_lastError = tr(stepKey) + L": " + describeSystemError(code);

    return false;
}

uint64_t freeDiskSpace(const std::wstring& directory)
{
    ULARGE_INTEGER available{};

    if (GetDiskFreeSpaceExW(directory.c_str(), &available, nullptr, nullptr) == 0) {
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
