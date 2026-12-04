#include "Secrets.h"

#include <windows.h>
#include <dpapi.h>
#include <wincrypt.h>

#include <vector>

#pragma comment(lib, "crypt32.lib")

namespace dl {

namespace {

constexpr wchar_t SECRET_DESCRIPTION[] = L"Downloader";
constexpr DWORD BASE64_FLAGS = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;

std::wstring toBase64(const BYTE* data, DWORD size)
{
    DWORD length = 0;
    CryptBinaryToStringW(data, size, BASE64_FLAGS, nullptr, &length);
    std::wstring text(length, L'\0');
    CryptBinaryToStringW(data, size, BASE64_FLAGS, text.data(), &length);
    text.resize(length);

    return text;
}

std::vector<BYTE> fromBase64(const std::wstring& text)
{
    DWORD size = 0;
    CryptStringToBinaryW(text.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr);
    std::vector<BYTE> bytes(size);

    if (!CryptStringToBinaryW(text.c_str(), 0, CRYPT_STRING_BASE64, bytes.data(), &size, nullptr, nullptr)) {
        return {};
    }

    bytes.resize(size);

    return bytes;
}

}  // namespace

std::wstring protectSecret(const std::wstring& plain)
{
    if (plain.empty()) {
        return {};
    }

    DATA_BLOB input{static_cast<DWORD>(plain.size() * sizeof(wchar_t)),
                    reinterpret_cast<BYTE*>(const_cast<wchar_t*>(plain.data()))};
    DATA_BLOB output{};

    if (!CryptProtectData(&input, SECRET_DESCRIPTION, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return {};
    }

    std::wstring encoded = toBase64(output.pbData, output.cbData);
    LocalFree(output.pbData);

    return encoded;
}

std::wstring unprotectSecret(const std::wstring& protectedBase64)
{
    std::vector<BYTE> bytes = fromBase64(protectedBase64);

    if (bytes.empty()) {
        return {};
    }

    DATA_BLOB input{static_cast<DWORD>(bytes.size()), bytes.data()};
    DATA_BLOB output{};

    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) {
        return {};
    }

    std::wstring plain(reinterpret_cast<const wchar_t*>(output.pbData), output.cbData / sizeof(wchar_t));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);

    return plain;
}

}  // namespace dl
