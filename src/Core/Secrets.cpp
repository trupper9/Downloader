#include "Secrets.h"

#include <windows.h>
#include <dpapi.h>
#include <wincrypt.h>

#include <cstring>
#include <string_view>
#include <vector>

#pragma comment(lib, "crypt32.lib")

namespace dl {

namespace {

constexpr const wchar_t* SECRET_DESCRIPTION = L"Downloader";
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

    if (CryptStringToBinaryW(text.c_str(), 0, CRYPT_STRING_BASE64, bytes.data(), &size, nullptr, nullptr) == 0) {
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

    std::vector<BYTE> plainBytes(plain.size() * sizeof(wchar_t));
    std::memcpy(plainBytes.data(), plain.data(), plainBytes.size());
    DATA_BLOB input{.cbData = static_cast<DWORD>(plainBytes.size()), .pbData = plainBytes.data()};
    DATA_BLOB output{};
    const BOOL isProtected =
        CryptProtectData(&input, SECRET_DESCRIPTION, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    SecureZeroMemory(plainBytes.data(), plainBytes.size());

    if (isProtected == 0) {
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

    DATA_BLOB input{.cbData = static_cast<DWORD>(bytes.size()), .pbData = bytes.data()};
    DATA_BLOB output{};

    if (CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output) == 0) {
        return {};
    }

    std::wstring plain(output.cbData / sizeof(wchar_t), L'\0');
    std::memcpy(plain.data(), output.pbData, plain.size() * sizeof(wchar_t));
    SecureZeroMemory(output.pbData, output.cbData);
    LocalFree(output.pbData);

    return plain;
}

}  // namespace dl
