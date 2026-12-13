#include "StreamCrypto.h"

#include <algorithm>
#include <limits>
#include <memory>

#include <windows.h>

#include <bcrypt.h>

#pragma comment(lib, "bcrypt.lib")

namespace dl {

namespace {

constexpr unsigned BITS_PER_BYTE = 8;

struct KeyCloser
{
    void operator()(BCRYPT_KEY_HANDLE key) const noexcept { BCryptDestroyKey(key); }
};

using KeyHandle = std::unique_ptr<void, KeyCloser>;

KeyHandle aesKey(std::span<const uint8_t, AES_BLOCK_BYTES> key)
{
    // BCrypt wants a writable buffer for the secret; the copy is wiped right after.
    std::array<uint8_t, AES_BLOCK_BYTES> secret{};
    std::ranges::copy(key, secret.begin());
    BCRYPT_KEY_HANDLE handle = nullptr;
    const NTSTATUS status = BCryptGenerateSymmetricKey(BCRYPT_AES_CBC_ALG_HANDLE, &handle, nullptr, 0, secret.data(),
                                                       static_cast<ULONG>(secret.size()), 0);
    SecureZeroMemory(secret.data(), secret.size());

    if (!BCRYPT_SUCCESS(status)) {
        return nullptr;
    }

    return KeyHandle(handle);
}

} // namespace

std::optional<std::vector<uint8_t>> decryptAes128Cbc(std::span<const uint8_t> data,
                                                     std::span<const uint8_t, AES_BLOCK_BYTES> key,
                                                     std::span<const uint8_t, AES_BLOCK_BYTES> iv)
{
    if (data.empty() || data.size() % AES_BLOCK_BYTES != 0 || data.size() > std::numeric_limits<ULONG>::max()) {
        return std::nullopt;
    }

    const KeyHandle handle = aesKey(key);

    if (!handle) {
        return std::nullopt;
    }

    // Decrypted in place; BCrypt also updates the IV buffer, so it gets its own copy.
    std::array<uint8_t, AES_BLOCK_BYTES> chain{};
    std::ranges::copy(iv, chain.begin());
    std::vector<uint8_t> plain(data.begin(), data.end());
    const auto size = static_cast<ULONG>(plain.size());
    ULONG written = 0;
    const NTSTATUS status =
        BCryptDecrypt(handle.get(), plain.data(), size, nullptr, chain.data(), static_cast<ULONG>(chain.size()),
                      plain.data(), size, &written, BCRYPT_BLOCK_PADDING);

    if (!BCRYPT_SUCCESS(status) || written > size) {
        return std::nullopt;
    }

    plain.resize(written);

    return plain;
}

std::array<uint8_t, AES_BLOCK_BYTES> sequenceIv(uint64_t sequence)
{
    std::array<uint8_t, AES_BLOCK_BYTES> iv{};

    for (size_t i = 0; i < sizeof(sequence); ++i) {
        iv.at(AES_BLOCK_BYTES - 1 - i) = static_cast<uint8_t>(sequence >> (i * BITS_PER_BYTE));
    }

    return iv;
}

} // namespace dl
