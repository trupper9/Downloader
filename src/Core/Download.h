#ifndef DOWNLOADER_CORE_DOWNLOAD_H
#define DOWNLOADER_CORE_DOWNLOAD_H

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "Http.h"
#include "Media.h"
#include "PartFile.h"
#include "RateLimiter.h"
#include "Remote.h"
#include "SegmentMap.h"

namespace dl {

constexpr int DEFAULT_CONNECTIONS = 8;
constexpr int MAX_CONNECTIONS = 32;
constexpr uint64_t DEFAULT_MIN_SEGMENT_BYTES = 1024 * 1024;

enum class DownloadStatus { Queued, Connecting, Downloading, Paused, Completed, Failed };

std::wstring statusKey(DownloadStatus status); // "queued", "paused"... (saved to disk)
std::optional<DownloadStatus> statusFromKey(const std::wstring& key);
std::wstring statusLabel(DownloadStatus status); // text for the interface
bool isActive(DownloadStatus status);            // Connecting or Downloading

struct DownloadRequest
{
    std::wstring url;
    std::wstring directory;
    std::wstring fileName; // empty = use the name the server suggests
    std::vector<std::wstring> headers;
    std::wstring category;
    std::wstring partDirectory; // where .dlpart/.dlstate live; empty = next to the final file
    bool overwrite = false;     // when done, replace a file with the same name instead of numbering
    int maxConnections = DEFAULT_CONNECTIONS;
    uint64_t minSegmentBytes = DEFAULT_MIN_SEGMENT_BYTES;
    uint64_t speedLimit = 0; // bytes/s for this download only, on top of the global limit; 0 = no limit
    MediaKind media = MediaKind::File;
    std::wstring quality; // videos: the quality chosen in the capture window; empty = the best
    std::wstring audio;   // videos: the audio track chosen; empty = automatic
};

constexpr int DEFAULT_RETRY_LIMIT = 10;
constexpr std::chrono::seconds DEFAULT_RETRY_DELAY{5};

// Tuning that comes from the settings and applies from the next start().
struct DownloadTuning
{
    std::shared_ptr<const HttpSession> session;
    int maxConnections = DEFAULT_CONNECTIONS;
    int retryAttempts = DEFAULT_RETRY_LIMIT; // 0 = try forever
    std::chrono::seconds retryDelay = DEFAULT_RETRY_DELAY;
    std::optional<Credentials> login;
    bool useServerTime = false;
    std::wstring ffmpegPath; // videos: empty = look for it
    std::wstring ytDlpPath;
};

struct DownloadProgress
{
    DownloadStatus status = DownloadStatus::Queued;
    std::wstring fileName;
    std::wstring filePath;
    std::optional<uint64_t> totalBytes;
    uint64_t receivedBytes = 0;
    double bytesPerSecond = 0.0;
    int connections = 0;
    bool resumable = false;
    std::wstring error;
    std::vector<Segment> segments; // only the ones still unfinished
};

// A segmented download. start()/pause() can be called from any thread; the work
// runs on its own control thread, with up to `maxConnections` connection threads.
class Download
{
public:
    using Listener = std::function<void(const DownloadProgress&)>;

    Download(RateLimiter& limiter, DownloadRequest request, Listener listener);
    ~Download();
    Download(const Download&) = delete;
    Download& operator=(const Download&) = delete;

    void setTuning(const DownloadTuning& tuning); // call before start()
    void start();
    void pause();
    void stop(); // pauses and waits for the threads to end
    // Waits for the thread of a finished download and gives its handle back to the system. Without
    // this, each finished download kept a thread handle open until it left the list.
    void reapFinishedThread();
    void markQueued();
    void restoreIdleStatus(DownloadStatus status, const std::wstring& error); // saved Paused or Failed
    void markCompleted(const std::wstring& filePath, uint64_t size);          // restores the history
    void discardPartialFiles();                                               // only with the download stopped
    void restoreSavedProgress();                 // reads the .dlstate to show progress before resuming
    void setSpeedLimit(uint64_t bytesPerSecond); // applies at once, even in the middle of a download
    // Applies at once too: extra connections leave after the chunk they are reading (their part goes back
    // to the others) and missing ones start on the next monitor tick.
    void setConnectionLimit(int connections);

    bool isRunning() const;
    DownloadProgress progress() const;
    DownloadRequest request() const;

private:
    enum class FetchOutcome { Done, Retry, Throttled, Stopped, Fatal, OverLimit };

    // Records the request so pause() can cancel it from another thread.
    class RequestTracker
    {
    public:
        RequestTracker(Download& owner, HttpRequest& request);
        ~RequestTracker();
        RequestTracker(const RequestTracker&) = delete;
        RequestTracker& operator=(const RequestTracker&) = delete;

    private:
        Download& m_owner;
        HttpRequest& m_request;
    };

    void pauseQueued();
    void requestStop();
    void joinThread();
    void run();
    std::optional<RemoteFile> probe();
    std::optional<RemoteFile> probeOnce();
    bool prepareTarget(const RemoteFile& remote);
    void resolveFileName(const RemoteFile& remote);
    bool restoreFromState(const RemoteFile& remote);
    bool startFresh();

    int workerCount() const;
    bool overLimit(int worker) const;
    void runWorkers();
    void startMissingWorkers(std::vector<std::jthread>& workers);
    void workerLoop(int worker);
    bool workUntilDone(int worker);
    bool retryAfter(FetchOutcome outcome, int& failures);
    FetchOutcome fetchSegment(size_t index, int worker);
    RequestSpec segmentRequest(uint64_t position, uint64_t end) const;
    std::optional<FetchOutcome> rejectResponse(const HttpRequest& http, uint64_t position);
    FetchOutcome streamBody(HttpRequest& http, size_t index, int worker);
    FetchOutcome finishStream(size_t index);
    FetchOutcome transportFailure(const std::wstring& error);
    void waitForWorkers();
    void publishSpeed(double bytesPerSecond);
    void monitor(std::vector<std::jthread>& workers);

    void runMedia();
    void finishMedia(const std::wstring& outputPath);
    std::wstring mediaFolder() const;
    bool isMedia() const;

    void conclude();
    void finishCompleted();
    void finishRun(DownloadStatus status);
    void saveState();

    DownloadTuning tuning() const;
    bool retryLimitReached(int failures) const;
    std::chrono::seconds retryDelay() const;
    void applyServerTime(const std::wstring& path) const;

    void recordError(const std::wstring& error);
    void abort(const std::wstring& reason);
    void cancelRequests();
    bool stopping() const;
    bool waitFor(std::chrono::milliseconds delay);
    void setStatus(DownloadStatus status);
    void notify();

    uint64_t receivedBytes() const;
    std::wstring partPath() const;
    std::wstring statePath() const;
    std::wstring finalPathFor(const std::wstring& fileName) const;
    std::wstring partDirectory() const;

    RateLimiter& m_limiter;
    RateLimiter m_ownLimiter; // limit for this download only
    const Listener m_listener;

    mutable std::mutex m_mutex; // guards the fields up to m_speed
    DownloadRequest m_request;
    DownloadTuning m_tuning;
    DownloadStatus m_status = DownloadStatus::Queued;
    std::wstring m_error;
    std::wstring m_completedPath;
    RemoteFile m_remote;
    std::optional<uint64_t> m_totalSize;
    bool m_rangeable = false;
    double m_speed = 0.0;

    std::shared_ptr<const HttpSession> m_runSession; // fixed during one run

    SegmentMap m_segments;
    PartFile m_file;

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stopFlag{false};
    std::atomic<bool> m_pauseRequested{false};
    std::atomic<bool> m_aborted{false};
    std::atomic<int> m_activeWorkers{0};
    std::atomic<uint64_t> m_mediaReceived{0}; // videos have no byte map: the pieces count what arrived
    // Worker slots that may (re)start: never started in this run, or left because the limit went down.
    std::array<std::atomic<bool>, MAX_CONNECTIONS> m_freeSlots{};

    mutable std::mutex m_requestsMutex;
    std::set<HttpRequest*> m_requests;

    std::mutex m_wakeMutex;
    std::condition_variable m_wake;
    std::mutex m_threadMutex; // guards m_thread: start, wait and collect
    std::thread m_thread;
};

} // namespace dl

#endif // DOWNLOADER_CORE_DOWNLOAD_H
