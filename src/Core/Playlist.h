#ifndef DOWNLOADER_CORE_PLAYLIST_H
#define DOWNLOADER_CORE_PLAYLIST_H

// Video streams: HLS playlists (.m3u8) and DASH manifests (.mpd) turned into lists of pieces to fetch.
// Everything here only reads text; the input comes from the web, so it is bounded and never trusted.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Http.h"

namespace dl {

enum class StreamKind { Hls, Dash };

constexpr size_t STREAM_IV_BYTES = 16;
using StreamIv = std::array<uint8_t, STREAM_IV_BYTES>;

// One thing to fetch, in order.
struct StreamPiece
{
    std::wstring url; // absolute
    std::optional<ByteRange> range;
    std::wstring keyUrl;        // HLS AES-128 key; empty = not encrypted
    std::optional<StreamIv> iv; // empty = use sequenceIv(sequence)
    uint64_t sequence = 0;
};

// One HLS media playlist or one DASH Representation, ready to download.
struct StreamTrack
{
    std::optional<StreamPiece> init; // EXT-X-MAP or DASH Initialization
    std::vector<StreamPiece> pieces;
    double durationSeconds = 0;
    bool fragmentedMp4 = false; // false means MPEG-TS (or a WebM / whole file)
    bool drm = false;           // SAMPLE-AES, a key format other than identity, or DASH ContentProtection
    bool isLive = false;        // HLS without EXT-X-ENDLIST; DASH type="dynamic"
};

// A choice shown to the user ("1080p", "720p"...).
struct StreamVariant
{
    std::wstring url; // HLS: media playlist URL. DASH: the MPD URL (same for all)
    std::wstring id;  // DASH Representation id; HLS: empty
    uint64_t bandwidth = 0;
    int width = 0;
    int height = 0;
    std::wstring codecs;
    std::wstring audioGroup; // HLS EXT-X-STREAM-INF AUDIO="..."
};

struct StreamAudio
{
    std::wstring url; // HLS: media playlist URL. DASH: the MPD URL
    std::wstring id;  // DASH Representation id; HLS: empty
    std::wstring groupId;
    std::wstring language;
    std::wstring name;
    uint64_t bandwidth = 0;
    bool isDefault = false;
};

struct StreamInfo
{
    StreamKind kind = StreamKind::Hls;
    std::vector<StreamVariant> variants; // best first (height, then bandwidth)
    std::vector<StreamAudio> audios;
    bool isLive = false; // HLS media playlist without EXT-X-ENDLIST; DASH type="dynamic"
    bool drm = false;    // SAMPLE-AES, a key format other than identity, or DASH ContentProtection
};

// By content type, or by a path ending in .m3u8 / .mpd (the query is ignored).
std::optional<StreamKind> streamKindOf(const std::wstring& url, const std::wstring& contentType);

// Starts with #EXTM3U (after an optional BOM and whitespace).
bool isHlsText(std::string_view text);

// Has EXT-X-STREAM-INF: a list of qualities rather than a list of segments.
bool isHlsMaster(std::string_view text);

// For a master playlist: its variants and audio renditions. For a media playlist: one variant pointing at baseUrl.
StreamInfo parseHlsMaster(std::string_view text, const std::wstring& baseUrl);

StreamTrack parseHlsMedia(std::string_view text, const std::wstring& baseUrl);

StreamInfo parseDashManifest(std::string_view xml, const std::wstring& baseUrl);

// The pieces of one video or audio Representation of the first Period.
StreamTrack dashTrack(std::string_view xml, const std::wstring& baseUrl, const std::wstring& representationId);

// "1080p", or "2.5 Mbps" when there is no resolution.
std::wstring variantLabel(const StreamVariant& variant);

} // namespace dl

#endif // DOWNLOADER_CORE_PLAYLIST_H
