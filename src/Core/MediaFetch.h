#ifndef DOWNLOADER_CORE_MEDIA_FETCH_H
#define DOWNLOADER_CORE_MEDIA_FETCH_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "Http.h"
#include "Media.h"
#include "RateLimiter.h"

namespace dl {

struct DownloadRequest;

// Everything a video download needs from the Download that runs it.
struct MediaJob
{
    const HttpSession* session = nullptr;
    MediaKind kind = MediaKind::Hls;
    std::wstring url;
    std::vector<std::wstring> headers;
    std::optional<Credentials> login;
    std::wstring quality;    // the choice made in the capture window; empty = the best
    std::wstring audio;      // the audio track chosen; empty = automatic
    std::wstring workFolder; // pieces and intermediate files; survives a pause, so the download resumes
    int connections = 4;
    int retryAttempts = 10; // 0 = try forever
    std::chrono::seconds retryDelay{5};
    std::wstring ffmpegPath; // empty = look for it
    std::wstring ytDlpPath;  // empty = look for it
    RateLimiter* limiter = nullptr;
    RateLimiter* ownLimiter = nullptr;
    const std::atomic<bool>* stop = nullptr;
    // Each request in flight is announced (true) and withdrawn (false), so a pause can cancel it.
    std::function<void(HttpRequest& request, bool active)> track;
    std::function<void(uint64_t received, std::optional<uint64_t> total)> progress;
    std::function<void()> downloading; // the list was read and the pieces started
};

struct MediaOutcome
{
    enum class Kind { Done, Stopped, Failed };
    Kind kind = Kind::Failed;
    std::wstring error;
    std::wstring outputPath; // the finished file, inside the work folder
};

MediaOutcome fetchMedia(const MediaJob& job);

// One quality offered in the capture window; `value` goes back in MediaJob::quality.
struct MediaChoice
{
    std::wstring label; // "1080p", "Audio only"...
    std::wstring value;
};

// What the capture window shows about a video before it starts.
struct MediaDetails
{
    std::vector<MediaChoice> qualities; // best first
    std::wstring title;                 // sites: the video title
    std::optional<uint64_t> seconds;    // duration, when known
    std::wstring error;
    bool drm = false;
    bool live = false;
};

// The video to inspect.
struct MediaQuery
{
    MediaKind kind = MediaKind::Hls;
    std::wstring url;
    std::vector<std::wstring> headers;
    std::wstring ytDlpPath;
};

// Reads the list (HLS, DASH) or asks yt-dlp (sites). Blocks: call off the window thread.
MediaDetails inspectMedia(const HttpSession& session, const MediaQuery& query, const std::atomic<bool>& cancelled);

// Deletes the work folder of a video download and what is inside it.
void removeWorkFolder(const std::wstring& folder);

} // namespace dl

#endif // DOWNLOADER_CORE_MEDIA_FETCH_H
