#ifndef DOWNLOADER_CORE_MEDIA_H
#define DOWNLOADER_CORE_MEDIA_H

#include <optional>
#include <string>
#include <string_view>

namespace dl {

// What a download fetches: a plain file, a stream made of many pieces (HLS, DASH), or a page that
// yt-dlp knows how to read (YouTube and other sites with their own players).
enum class MediaKind { File, Hls, Dash, Site };

// Name of a video when neither the page nor the user gave one.
constexpr std::wstring_view DEFAULT_VIDEO_NAME = L"video.mp4";

std::wstring mediaKey(MediaKind kind); // "file", "hls", "dash", "site" (saved to disk and sent by the extension)
std::optional<MediaKind> mediaFromKey(const std::wstring& key);

} // namespace dl

#endif // DOWNLOADER_CORE_MEDIA_H
