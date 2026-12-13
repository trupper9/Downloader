#include "Download.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <thread>

#include <shlobj.h>

#include "Localization.h"
#include "MediaFetch.h"
#include "Remote.h"
#include "SpeedMeter.h"
#include "StateFile.h"
#include "Text.h"
#include "Zone.h"

#pragma comment(lib, "shell32.lib")

namespace dl {

namespace {

constexpr uint32_t CHUNK_BYTES = 256 * 1024;
static_assert(CHUNK_BYTES <= DEFAULT_MIN_SEGMENT_BYTES, "a chunk must never pass the middle of a split segment");

constexpr std::chrono::milliseconds MONITOR_INTERVAL{250};
constexpr std::chrono::seconds SAVE_INTERVAL{3};

constexpr std::wstring_view PART_EXTENSION = L".dlpart";
constexpr std::wstring_view STATE_EXTENSION = L".dlstate";
constexpr std::wstring_view MEDIA_FOLDER_EXTENSION = L".dlmedia";
constexpr std::wstring_view WEAK_ETAG_PREFIX = L"W/";

struct StatusText
{
    DownloadStatus status;
    std::wstring_view key;     // saved in the download list
    std::string_view labelKey; // text shown in the interface (Localization)
};

constexpr std::array<StatusText, 6> STATUS_TEXTS = {{
    {.status = DownloadStatus::Queued, .key = L"queued", .labelKey = "status.queued"},
    {.status = DownloadStatus::Connecting, .key = L"connecting", .labelKey = "status.connecting"},
    {.status = DownloadStatus::Downloading, .key = L"downloading", .labelKey = "status.downloading"},
    {.status = DownloadStatus::Paused, .key = L"paused", .labelKey = "status.paused"},
    {.status = DownloadStatus::Completed, .key = L"completed", .labelKey = "status.completed"},
    {.status = DownloadStatus::Failed, .key = L"failed", .labelKey = "status.failed"},
}};

const StatusText& statusText(DownloadStatus status)
{
    const auto found =
        std::ranges::find_if(STATUS_TEXTS, [status](const StatusText& text) { return text.status == status; });

    return *found;
}

// Validator for If-Range: a strong ETag, then Last-Modified, then none.
std::wstring ifRangeValidator(const std::wstring& etag, const std::wstring& lastModified)
{
    if (!etag.empty() && !startsWith(etag, WEAK_ETAG_PREFIX)) {
        return etag;
    }

    return lastModified;
}

// Is there a stopped download of this same URL with this name? Then the name is ours, not taken.
bool isResumeOf(const std::wstring& statePath, const std::wstring& url)
{
    const std::optional<ResumeState> saved = loadResumeState(statePath);
    return saved && saved->url == url;
}

bool sameRemoteFile(const ResumeState& saved, const std::wstring& etag, const std::wstring& lastModified)
{
    if (!saved.etag.empty() && !etag.empty()) {
        return saved.etag == etag;
    }

    if (!saved.lastModified.empty() && !lastModified.empty()) {
        return saved.lastModified == lastModified;
    }

    return true;
}

} // namespace

std::wstring statusKey(DownloadStatus status)
{
    return std::wstring(statusText(status).key);
}

std::optional<DownloadStatus> statusFromKey(const std::wstring& key)
{
    const auto found = std::ranges::find_if(STATUS_TEXTS, [&key](const StatusText& text) { return text.key == key; });

    if (found == STATUS_TEXTS.end()) {
        return std::nullopt;
    }

    return found->status;
}

std::wstring statusLabel(DownloadStatus status)
{
    return tr(statusText(status).labelKey);
}

bool isActive(DownloadStatus status)
{
    return status == DownloadStatus::Connecting || status == DownloadStatus::Downloading;
}

Download::RequestTracker::RequestTracker(Download& owner, HttpRequest& request) : m_owner(owner), m_request(request)
{
    const std::scoped_lock lock(m_owner.m_requestsMutex);
    m_owner.m_requests.insert(&m_request);
}

Download::RequestTracker::~RequestTracker()
{
    const std::scoped_lock lock(m_owner.m_requestsMutex);
    m_owner.m_requests.erase(&m_request);
}

Download::Download(RateLimiter& limiter, DownloadRequest request, Listener listener)
    : m_limiter(limiter), m_listener(std::move(listener)), m_request(std::move(request))
{
    m_request.maxConnections = std::clamp(m_request.maxConnections, 1, MAX_CONNECTIONS);
    m_request.minSegmentBytes = std::max<uint64_t>(m_request.minSegmentBytes, CHUNK_BYTES);
    m_ownLimiter.setLimit(m_request.speedLimit);
}

void Download::setSpeedLimit(uint64_t bytesPerSecond)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_request.speedLimit = bytesPerSecond;
    }

    m_ownLimiter.setLimit(bytesPerSecond);
}

void Download::setConnectionLimit(int connections)
{
    const std::scoped_lock lock(m_mutex);
    m_request.maxConnections = std::clamp(connections, 1, MAX_CONNECTIONS);
}

void Download::setTuning(const DownloadTuning& tuning)
{
    const std::scoped_lock lock(m_mutex);
    m_tuning = tuning;
    m_request.maxConnections = std::clamp(tuning.maxConnections, 1, MAX_CONNECTIONS);
}

Download::~Download()
{
    requestStop();
    const std::scoped_lock threadLock(m_threadMutex);
    joinThread();
}

void Download::start()
{
    if (m_running.exchange(true)) {
        return;
    }

    const std::scoped_lock threadLock(m_threadMutex);
    joinThread();
    m_stopFlag = false;
    m_pauseRequested = false;
    m_aborted = false;
    {
        const std::scoped_lock lock(m_mutex);
        m_error.clear();
        m_speed = 0.0;
    }

    {
        const std::scoped_lock lock(m_mutex);
        m_runSession = m_tuning.session;
    }

    m_thread = std::thread(&Download::run, this);
}

void Download::pause()
{
    if (!m_running) {
        pauseQueued();
        return;
    }

    requestStop();
}

void Download::stop()
{
    pause();
    const std::scoped_lock threadLock(m_threadMutex);
    joinThread();
}

// Only tries: if another thread is starting or stopping this download, that thread takes care of it.
void Download::reapFinishedThread()
{
    const std::unique_lock threadLock(m_threadMutex, std::try_to_lock);

    if (!threadLock.owns_lock() || m_running || !m_thread.joinable()) {
        return;
    }

    if (m_thread.get_id() == std::this_thread::get_id()) {
        return;
    }

    m_thread.join();
}

void Download::restoreIdleStatus(DownloadStatus status, const std::wstring& error)
{
    if (m_running) {
        return;
    }

    const std::scoped_lock lock(m_mutex);
    m_status = status;
    m_error = error;
}

// The previous thread has ended or is ending. If the caller is that same thread
// (through the listener), it cannot wait for itself: it just lets go.
void Download::joinThread()
{
    if (m_thread.joinable() && m_thread.get_id() == std::this_thread::get_id()) {
        m_thread.detach();
    }

    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void Download::pauseQueued()
{
    {
        const std::scoped_lock lock(m_mutex);

        if (m_status != DownloadStatus::Queued) {
            return;
        }

        m_status = DownloadStatus::Paused;
    }

    notify();
}

void Download::requestStop()
{
    m_pauseRequested = true;
    m_stopFlag = true;
    cancelRequests();
    m_wake.notify_all();
}

void Download::restoreSavedProgress()
{
    const std::optional<ResumeState> saved = loadResumeState(statePath());

    if (!saved) {
        return;
    }

    {
        const std::scoped_lock lock(m_mutex);
        m_totalSize = saved->totalSize;
        m_rangeable = true;
    }

    m_segments.restore(saved->segments);
}

void Download::markQueued()
{
    if (m_running) {
        return;
    }

    setStatus(DownloadStatus::Queued);
}

void Download::markCompleted(const std::wstring& filePath, uint64_t size)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_completedPath = filePath;
        m_totalSize = size;
        m_status = DownloadStatus::Completed;
    }

    m_segments.reset(size);
    m_segments.advance(0, size);
    m_mediaReceived = size;
}

void Download::discardPartialFiles()
{
    if (m_running) {
        return;
    }

    if (isMedia()) {
        removeWorkFolder(mediaFolder());
    }

    DeleteFileW(partPath().c_str());
    DeleteFileW(statePath().c_str());
}

bool Download::isRunning() const
{
    return m_running;
}

DownloadProgress Download::progress() const
{
    DownloadProgress progress;
    {
        const std::scoped_lock lock(m_mutex);
        progress.status = m_status;
        progress.fileName = m_request.fileName;
        progress.filePath = m_completedPath;
        progress.totalBytes = m_totalSize;
        progress.bytesPerSecond = m_speed;
        progress.resumable = m_rangeable;
        progress.error = m_error;
    }

    {
        const std::scoped_lock lock(m_requestsMutex);
        progress.connections = static_cast<int>(m_requests.size());
    }

    progress.receivedBytes = receivedBytes();
    progress.segments = m_segments.pending();

    return progress;
}

DownloadRequest Download::request() const
{
    const std::scoped_lock lock(m_mutex);
    return m_request;
}

void Download::run()
{
    if (isMedia()) {
        runMedia();
        return;
    }

    setStatus(DownloadStatus::Connecting);
    const std::optional<RemoteFile> remote = probe();

    if (!remote || !prepareTarget(*remote)) {
        conclude();
        return;
    }

    setStatus(DownloadStatus::Downloading);
    runWorkers();
    conclude();
}

std::optional<RemoteFile> Download::probe()
{
    for (int attempt = 1; !stopping(); ++attempt) {
        std::optional<RemoteFile> remote = probeOnce();

        if (remote) {
            return remote;
        }

        if (m_aborted || retryLimitReached(attempt) || !waitFor(retryDelay())) {
            return std::nullopt;
        }
    }

    return std::nullopt;
}

std::optional<RemoteFile> Download::probeOnce()
{
    const DownloadRequest request = this->request();

    if (!m_runSession) {
        abort(tr("error.noSession"));
        return std::nullopt;
    }

    RequestSpec spec = probeRequest(request.url, request.headers);
    spec.login = tuning().login;
    HttpRequest http(*m_runSession, spec);
    const RequestTracker tracker(*this, http);

    if (stopping()) {
        return std::nullopt;
    }

    if (!http.send()) {
        recordError(http.lastError());
        return std::nullopt;
    }

    const ProbeResult result = describeProbeResponse(http, request.url);

    if (result.permanent) {
        abort(result.error);
        return std::nullopt;
    }

    if (!result.file) {
        recordError(result.error);
    }

    return result.file;
}

bool Download::prepareTarget(const RemoteFile& remote)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_remote = remote;
        m_totalSize = remote.totalSize;
        m_rangeable = remote.rangeable;
    }

    resolveFileName(remote);

    if (restoreFromState(remote)) {
        return true;
    }

    return startFresh();
}

void Download::resolveFileName(const RemoteFile& remote)
{
    if (!request().fileName.empty()) {
        return;
    }

    const std::wstring directory = request().directory;
    const std::wstring parts = partDirectory();
    const auto isTaken = [&directory, &parts, &remote](const std::wstring& name) {
        const std::wstring partBase = joinPath(parts, name);

        if (isResumeOf(partBase + std::wstring(STATE_EXTENSION), remote.finalUrl)) {
            return false;
        }

        return fileExists(joinPath(directory, name)) || fileExists(partBase + std::wstring(PART_EXTENSION));
    };

    const std::wstring name = uniqueFileName(remote.suggestedName, isTaken);
    const std::scoped_lock lock(m_mutex);
    m_request.fileName = name;
}

bool Download::restoreFromState(const RemoteFile& remote)
{
    if (!remote.rangeable) {
        return false;
    }

    const std::optional<ResumeState> saved = loadResumeState(statePath());

    if (!saved || saved->totalSize != remote.totalSize || saved->segments.empty()) {
        return false;
    }

    if (!sameRemoteFile(*saved, remote.etag, remote.lastModified)) {
        return false;
    }

    if (!m_file.openExisting(partPath())) {
        return false;
    }

    m_segments.restore(saved->segments);

    return true;
}

bool Download::startFresh()
{
    DeleteFileW(statePath().c_str());
    const std::wstring directory = request().directory;
    SHCreateDirectoryExW(nullptr, directory.c_str(), nullptr);
    SHCreateDirectoryExW(nullptr, partDirectory().c_str(), nullptr);

    const std::optional<uint64_t> total = m_remote.totalSize;
    const uint64_t available = freeDiskSpace(directory);

    if (total && available != 0 && available < *total) {
        abort(trf("error.diskSpace", formatBytes(*total), formatBytes(available)));
        return false;
    }

    if (!m_file.create(partPath(), total.value_or(0))) {
        abort(m_file.lastError());
        return false;
    }

    m_segments.reset(total.value_or(UNKNOWN_END));

    return true;
}

int Download::workerCount() const
{
    const std::scoped_lock lock(m_mutex);

    if (!m_rangeable) {
        return 1;
    }

    return m_request.maxConnections;
}

bool Download::overLimit(int worker) const
{
    return worker >= workerCount();
}

void Download::runWorkers()
{
    for (std::atomic<bool>& slot : m_freeSlots) {
        slot = true;
    }

    m_activeWorkers = 0;
    {
        std::vector<std::jthread> workers(MAX_CONNECTIONS);
        startMissingWorkers(workers);
        monitor(workers);
    }

    saveState();
}

// Starts a worker in every free slot below the limit. A slot a worker left for any reason other than the
// limit stays closed (the server refused it, or the retries ran out).
void Download::startMissingWorkers(std::vector<std::jthread>& workers)
{
    const int limit = workerCount();

    for (int worker = 0; worker < limit && !stopping(); ++worker) {
        const auto slot = static_cast<size_t>(worker);

        if (!m_freeSlots.at(slot).exchange(false)) {
            continue;
        }

        ++m_activeWorkers;
        // Assigning joins the thread that left this slot before, which has already ended.
        workers.at(slot) = std::jthread(&Download::workerLoop, this, worker);
    }
}

void Download::workerLoop(int worker)
{
    const bool leftForLimit = workUntilDone(worker);
    --m_activeWorkers;

    // Its slot may start again if the limit goes back up.
    if (leftForLimit) {
        m_freeSlots.at(static_cast<size_t>(worker)) = true;
    }

    m_wake.notify_all();
}

// Takes segments until there is nothing left; returns true when it leaves only because the limit went down.
bool Download::workUntilDone(int worker)
{
    const uint64_t minSegment = request().minSegmentBytes;
    const bool allowSplit = m_rangeable;
    int failures = 0;

    while (!stopping()) {
        if (overLimit(worker)) {
            return true;
        }

        const std::optional<size_t> lease = m_segments.acquire(worker, minSegment, allowSplit);

        if (!lease) {
            return false;
        }

        const FetchOutcome outcome = fetchSegment(*lease, worker);
        m_segments.release(*lease);

        if (outcome == FetchOutcome::OverLimit) {
            return true;
        }

        if (outcome == FetchOutcome::Done) {
            failures = 0;
            continue;
        }

        if (!retryAfter(outcome, failures)) {
            return false;
        }
    }

    return false;
}

// After a fetch that did not finish its segment: true to try again (after the retry delay).
bool Download::retryAfter(FetchOutcome outcome, int& failures)
{
    if (outcome == FetchOutcome::Stopped || outcome == FetchOutcome::Fatal) {
        return false;
    }

    // The server refused one more connection: carry on with fewer, but never with none.
    if (outcome == FetchOutcome::Throttled && m_activeWorkers > 1) {
        return false;
    }

    ++failures;

    return !retryLimitReached(failures) && waitFor(retryDelay());
}

Download::FetchOutcome Download::fetchSegment(size_t index, int worker)
{
    if (!m_rangeable) {
        m_segments.rewind(index);
    }

    const uint64_t position = m_segments.position(index);
    HttpRequest http(*m_runSession, segmentRequest(position, m_segments.end(index)));
    const RequestTracker tracker(*this, http);

    if (stopping()) {
        return FetchOutcome::Stopped;
    }

    if (!http.send()) {
        return transportFailure(http.lastError());
    }

    const std::optional<FetchOutcome> rejected = rejectResponse(http, position);

    if (rejected) {
        return *rejected;
    }

    return streamBody(http, index, worker);
}

RequestSpec Download::segmentRequest(uint64_t position, uint64_t end) const
{
    const std::scoped_lock lock(m_mutex);
    RequestSpec spec{.url = m_remote.finalUrl,
                     .headers = m_request.headers,
                     .range = std::nullopt,
                     .ifRange = L"",
                     .login = m_tuning.login};

    // Connections go straight to the final URL; if it has another origin, the cookies and password
    // of the original site stay behind, as with a redirect.
    keepOnlyForOrigin(spec, m_request.url);

    if (!m_rangeable) {
        return spec;
    }

    spec.range = ByteRange{.first = position, .last = end - 1};
    spec.ifRange = ifRangeValidator(m_remote.etag, m_remote.lastModified);

    return spec;
}

std::optional<Download::FetchOutcome> Download::rejectResponse(const HttpRequest& http, uint64_t position)
{
    const uint32_t status = http.status();

    if (status == HTTP_PARTIAL) {
        const std::optional<uint64_t> first = firstByteFromContentRange(http.header(L"Content-Range"));

        if (first && *first != position) {
            abort(tr("error.wrongRange"));
            return FetchOutcome::Fatal;
        }

        return std::nullopt;
    }

    if (status == HTTP_OK && !m_rangeable) {
        return std::nullopt;
    }

    if (status == HTTP_OK) {
        // We asked for a Range with If-Range and got the whole file: it changed on the server.
        abort(tr("error.fileChanged"));

        return FetchOutcome::Fatal;
    }

    recordError(httpError(status));

    if (status == HTTP_TOO_MANY_REQUESTS || status == HTTP_SERVICE_UNAVAILABLE) {
        return FetchOutcome::Throttled;
    }

    if (isPermanentHttpError(status)) {
        abort(httpError(status));
        return FetchOutcome::Fatal;
    }

    return FetchOutcome::Retry;
}

Download::FetchOutcome Download::streamBody(HttpRequest& http, size_t index, int worker)
{
    std::vector<uint8_t> buffer(CHUNK_BYTES);

    while (!stopping()) {
        // The limit went down: what is left of this segment goes back to the other connections.
        if (overLimit(worker)) {
            return FetchOutcome::OverLimit;
        }

        const std::optional<uint32_t> received = http.read(buffer.data(), CHUNK_BYTES);

        if (!received) {
            return transportFailure(http.lastError());
        }

        if (*received == 0) {
            return finishStream(index);
        }

        if (!m_limiter.consume(*received, m_stopFlag) || !m_ownLimiter.consume(*received, m_stopFlag)) {
            return FetchOutcome::Stopped;
        }

        // Another connection may have shrunk this segment: write only what is still ours.
        const Slice slice = m_segments.nextSlice(index, *received);

        if (!m_file.writeAt(slice.offset, std::span(buffer).first(slice.length))) {
            abort(m_file.lastError());
            return FetchOutcome::Fatal;
        }

        if (m_segments.advance(index, slice.length)) {
            return FetchOutcome::Done;
        }
    }

    return FetchOutcome::Stopped;
}

Download::FetchOutcome Download::finishStream(size_t index)
{
    const uint64_t position = m_segments.position(index);

    if (m_segments.end(index) == UNKNOWN_END) {
        m_segments.closeAt(index, position);
        const std::scoped_lock lock(m_mutex);
        m_totalSize = position;

        return FetchOutcome::Done;
    }

    if (position >= m_segments.end(index)) {
        return FetchOutcome::Done;
    }

    return transportFailure(tr("error.connectionClosed"));
}

Download::FetchOutcome Download::transportFailure(const std::wstring& error)
{
    if (stopping()) {
        return FetchOutcome::Stopped;
    }

    recordError(error);

    return FetchOutcome::Retry;
}

void Download::waitForWorkers()
{
    std::unique_lock lock(m_wakeMutex);
    m_wake.wait_for(lock, MONITOR_INTERVAL, [this] { return m_activeWorkers == 0; });
}

void Download::publishSpeed(double bytesPerSecond)
{
    const std::scoped_lock lock(m_mutex);
    m_speed = bytesPerSecond;
}

void Download::monitor(std::vector<std::jthread>& workers)
{
    SpeedMeter meter;
    auto lastSave = std::chrono::steady_clock::now();

    while (m_activeWorkers > 0) {
        waitForWorkers();
        startMissingWorkers(workers);
        meter.sample(receivedBytes());
        publishSpeed(meter.bytesPerSecond());
        notify();
        const auto now = std::chrono::steady_clock::now();

        if (now - lastSave >= SAVE_INTERVAL) {
            saveState();
            lastSave = now;
        }
    }
}

bool Download::isMedia() const
{
    return request().media != MediaKind::File;
}

// Pieces and intermediate files of a video, next to where the .dlpart of a file would be.
std::wstring Download::mediaFolder() const
{
    return joinPath(partDirectory(), request().fileName + std::wstring(MEDIA_FOLDER_EXTENSION));
}

void Download::runMedia()
{
    setStatus(DownloadStatus::Connecting);
    const DownloadRequest current = request();
    const DownloadTuning settings = tuning();
    MediaJob job;
    job.session = m_runSession.get();
    job.kind = current.media;
    job.url = current.url;
    job.headers = current.headers;
    job.login = settings.login;
    job.quality = current.quality;
    job.audio = current.audio;
    job.workFolder = mediaFolder();
    job.connections = current.maxConnections;
    job.retryAttempts = settings.retryAttempts;
    job.retryDelay = settings.retryDelay;
    job.ffmpegPath = settings.ffmpegPath;
    job.ytDlpPath = settings.ytDlpPath;
    job.limiter = &m_limiter;
    job.ownLimiter = &m_ownLimiter;
    job.stop = &m_stopFlag;
    job.track = [this](HttpRequest& http, bool active) {
        const std::scoped_lock lock(m_requestsMutex);

        if (active) {
            m_requests.insert(&http);
            return;
        }

        m_requests.erase(&http);
    };

    job.progress = [this](uint64_t received, std::optional<uint64_t> total) {
        m_mediaReceived = received;
        {
            const std::scoped_lock lock(m_mutex);
            m_totalSize = total;
        }

        notify();
    };

    job.downloading = [this] {
        setStatus(DownloadStatus::Downloading);
    };

    SpeedMeter meter;
    std::atomic<bool> measuring{true};
    // The speed comes from the bytes counted, like the file downloads.
    std::jthread speed([this, &meter, &measuring] {
        while (measuring && !stopping()) {
            meter.sample(m_mediaReceived);
            publishSpeed(meter.bytesPerSecond());
            std::this_thread::sleep_for(MONITOR_INTERVAL);
        }
    });

    const MediaOutcome outcome = fetchMedia(job);
    measuring = false;
    speed = {};
    publishSpeed(0.0);

    if (outcome.kind == MediaOutcome::Kind::Done) {
        finishMedia(outcome.outputPath);
        return;
    }

    if (outcome.kind == MediaOutcome::Kind::Stopped && m_pauseRequested) {
        finishRun(DownloadStatus::Paused);
        return;
    }

    recordError(outcome.error);
    finishRun(DownloadStatus::Failed);
}

// The finished video takes the chosen name, with the extension of what really came out (.mp4, .ts, .webm...).
void Download::finishMedia(const std::wstring& outputPath)
{
    const DownloadRequest current = request();
    const std::filesystem::path chosen(current.fileName);
    const std::wstring extension = std::filesystem::path(outputPath).extension().wstring();
    const std::wstring wanted = chosen.stem().wstring() + extension;
    const std::wstring directory = current.directory;
    const bool overwrite = current.overwrite;
    const auto isTaken = [&directory, overwrite](const std::wstring& name) {
        return !overwrite && fileExists(joinPath(directory, name));
    };

    const std::wstring finalName = uniqueFileName(wanted, isTaken);
    const std::wstring finalPath = joinPath(directory, finalName);
    DWORD moveFlags = MOVEFILE_WRITE_THROUGH | MOVEFILE_COPY_ALLOWED;

    if (overwrite) {
        moveFlags |= MOVEFILE_REPLACE_EXISTING;
    }

    if (MoveFileExW(outputPath.c_str(), finalPath.c_str(), moveFlags) == 0) {
        recordError(trf("error.rename", describeSystemError(GetLastError())));
        finishRun(DownloadStatus::Failed);

        return;
    }

    const std::wstring folder = mediaFolder();
    std::error_code sizeError;
    const uint64_t size = std::filesystem::file_size(finalPath, sizeError);
    markFromInternet(finalPath, current.url, referrerOf(current.headers));
    {
        const std::scoped_lock lock(m_mutex);
        m_request.fileName = finalName;
        m_completedPath = finalPath;
        m_totalSize = size;
        m_error.clear();
    }

    m_mediaReceived = size;
    removeWorkFolder(folder);
    finishRun(DownloadStatus::Completed);
}

void Download::conclude()
{
    publishSpeed(0.0);

    if (m_file.isOpen() && !m_aborted && m_segments.complete()) {
        finishCompleted();
        return;
    }

    m_file.close();

    if (m_pauseRequested && !m_aborted) {
        finishRun(DownloadStatus::Paused);
        return;
    }

    finishRun(DownloadStatus::Failed);
}

void Download::finishCompleted()
{
    m_file.flush();
    m_file.close();
    const std::wstring directory = request().directory;
    const bool overwrite = request().overwrite;
    const auto isTaken = [&directory, overwrite](const std::wstring& name) {
        return !overwrite && fileExists(joinPath(directory, name));
    };

    const std::wstring finalName = uniqueFileName(request().fileName, isTaken);
    const std::wstring finalPath = finalPathFor(finalName);
    // COPY_ALLOWED: with the temporary folder on another drive, Windows copies and deletes the part.
    DWORD moveFlags = MOVEFILE_WRITE_THROUGH | MOVEFILE_COPY_ALLOWED;

    if (overwrite) {
        moveFlags |= MOVEFILE_REPLACE_EXISTING;
    }

    if (MoveFileExW(partPath().c_str(), finalPath.c_str(), moveFlags) == 0) {
        recordError(trf("error.rename", describeSystemError(GetLastError())));
        finishRun(DownloadStatus::Failed);

        return;
    }

    DeleteFileW(statePath().c_str());
    markFromInternet(finalPath, request().url, referrerOf(request().headers));
    applyServerTime(finalPath);
    {
        const std::scoped_lock lock(m_mutex);
        m_request.fileName = finalName;
        m_completedPath = finalPath;
        m_error.clear();
    }

    finishRun(DownloadStatus::Completed);
}

void Download::finishRun(DownloadStatus status)
{
    m_running = false;
    setStatus(status);
}

void Download::saveState()
{
    if (!m_rangeable || !m_file.isOpen()) {
        return;
    }

    ResumeState state;
    {
        const std::scoped_lock lock(m_mutex);
        state.url = m_remote.finalUrl;
        state.totalSize = m_totalSize.value_or(0);
        state.etag = m_remote.etag;
        state.lastModified = m_remote.lastModified;
    }

    // The segment snapshot comes before the flush, so the state never promises bytes that
    // have not reached the disk yet.
    state.segments = m_segments.pending();
    m_file.flush();
    saveResumeState(statePath(), state);
}

void Download::recordError(const std::wstring& error)
{
    const std::scoped_lock lock(m_mutex);
    m_error = error;
}

void Download::abort(const std::wstring& reason)
{
    recordError(reason);
    m_aborted = true;
    m_stopFlag = true;
    cancelRequests();
    m_wake.notify_all();
}

void Download::cancelRequests()
{
    const std::scoped_lock lock(m_requestsMutex);

    for (HttpRequest* request : m_requests) {
        request->cancel();
    }
}

bool Download::stopping() const
{
    return m_stopFlag;
}

bool Download::waitFor(std::chrono::milliseconds delay)
{
    std::unique_lock lock(m_wakeMutex);
    m_wake.wait_for(lock, delay, [this] { return stopping(); });

    return !stopping();
}

void Download::setStatus(DownloadStatus status)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_status = status;
    }

    notify();
}

void Download::notify()
{
    if (!m_listener) {
        return;
    }

    m_listener(progress());
}

uint64_t Download::receivedBytes() const
{
    if (isMedia()) {
        return m_mediaReceived;
    }

    const std::vector<Segment> pending = m_segments.pending();
    std::optional<uint64_t> total;
    {
        const std::scoped_lock lock(m_mutex);
        total = m_totalSize;
    }

    if (!pending.empty() && pending.front().end == UNKNOWN_END) {
        return pending.front().position;
    }

    uint64_t missing = 0;

    for (const Segment& segment : pending) {
        missing += segment.end - segment.position;
    }

    return total.value_or(0) - std::min(missing, total.value_or(0));
}

std::wstring Download::partDirectory() const
{
    const DownloadRequest current = request();

    if (current.partDirectory.empty()) {
        return current.directory;
    }

    return current.partDirectory;
}

std::wstring Download::partPath() const
{
    return joinPath(partDirectory(), request().fileName + std::wstring(PART_EXTENSION));
}

std::wstring Download::statePath() const
{
    return joinPath(partDirectory(), request().fileName + std::wstring(STATE_EXTENSION));
}

DownloadTuning Download::tuning() const
{
    const std::scoped_lock lock(m_mutex);
    return m_tuning;
}

bool Download::retryLimitReached(int failures) const
{
    const int limit = tuning().retryAttempts;
    return limit > 0 && failures > limit;
}

std::chrono::seconds Download::retryDelay() const
{
    return tuning().retryDelay;
}

// "Set the file date to the one given by the server" (Last-Modified).
void Download::applyServerTime(const std::wstring& path) const
{
    std::wstring lastModified;
    {
        const std::scoped_lock lock(m_mutex);

        if (!m_tuning.useServerTime) {
            return;
        }

        lastModified = m_remote.lastModified;
    }

    SYSTEMTIME systemTime{};
    FILETIME fileTime{};

    if (lastModified.empty() || (WinHttpTimeToSystemTime(lastModified.c_str(), &systemTime) == 0) ||
        (SystemTimeToFileTime(&systemTime, &fileTime) == 0)) {
        return;
    }

    HANDLE file = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    SetFileTime(file, &fileTime, nullptr, &fileTime);
    CloseHandle(file);
}

std::wstring Download::finalPathFor(const std::wstring& fileName) const
{
    return joinPath(request().directory, fileName);
}

} // namespace dl
