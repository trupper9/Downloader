#ifndef DOWNLOADER_CORE_STREAM_CRYPTO_H
#define DOWNLOADER_CORE_STREAM_CRYPTO_H

// HLS AES-128: each segment is AES-128-CBC with PKCS7 padding (RFC 8216 section 5.2).

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace dl {

constexpr size_t AES_BLOCK_BYTES = 16;

// Plain bytes with the PKCS7 padding removed; empty when the size, key or padding is wrong.
std::optional<std::vector<uint8_t>> decryptAes128Cbc(std::span<const uint8_t> data,
                                                     std::span<const uint8_t, AES_BLOCK_BYTES> key,
                                                     std::span<const uint8_t, AES_BLOCK_BYTES> iv);

// The IV HLS uses when EXT-X-KEY has none: the media sequence number, big-endian, in 16 bytes.
std::array<uint8_t, AES_BLOCK_BYTES> sequenceIv(uint64_t sequence);

} // namespace dl

#endif // DOWNLOADER_CORE_STREAM_CRYPTO_H
