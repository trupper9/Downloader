#include "MediaFetch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <thread>

#include "ExternalTool.h"
#include "Localization.h"
#include "PartFile.h"
#include "Playlist.h"
#include "Remote.h"
#include "StreamCrypto.h"
#include "Text.h"

namespace dl {

namespace {

constexpr uint32_t READ_BYTES = 256 * 1024;
constexpr uint64_t MAX_LIST_BYTES = 32ULL * 1024 * 1024;
constexpr uint64_t MAX_KEY_BYTES = 1024;
constexpr int MAX_PIECE_CONNECTIONS = 8;
constexpr std::chrono::milliseconds REPORT_INTERVAL{250};
constexpr std::wstring_view PIECE_EXTENSION = L".piece";
constexpr std::wstring_view TEMP_EXTENSION = L".tmp";
constexpr std::wstring_view OUTPUT_NAME = L"output";
constexpr std::wstring_view COOKIE_FILE = L"cookies.txt";
constexpr std::wstring_view PROGRESS_MARK = L"@@DL ";
constexpr std::wstring_view FILE_MARK = L"@@FILE ";
constexpr std::wstring_view NOT_AVAILABLE = L"NA";
constexpr std::wstring_view PROGRESS_TEMPLATE =
    L"download:@@DL %(progress.downloaded_bytes)s %(progress.total_bytes)s %(progress.total_bytes_estimate)s";

namespace fs = std::filesystem;

MediaOutcome stopped()
{
    return MediaOutcome{.kind = MediaOutcome::Kind::Stopped, .error = L"", .outputPath = L""};
}

MediaOutcome failed(const std::wstring& error)
{
    return MediaOutcome{.kind = MediaOutcome::Kind::Failed, .error = error, .outputPath = L""};
}

MediaOutcome done(const std::wstring& path)
{
    return MediaOutcome{.kind = MediaOutcome::Kind::Done, .error = L"", .outputPath = path};
}

bool isStopping(const MediaJob& job)
{
    return job.stop != nullptr && job.stop->load();
}

// Waits for the retry delay, but wakes up early when the download is paused.
bool waitRetry(const MediaJob& job)
{
    const auto deadline = std::chrono::steady_clock::now() + job.retryDelay;

    while (std::chrono::steady_clock::now() < deadline) {
        if (isStopping(job)) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return !isStopping(job);
}

bool retryLeft(const MediaJob& job, int failures)
{
    return job.retryAttempts == 0 || failures < job.retryAttempts;
}

RequestSpec specFor(const MediaJob& job, const std::wstring& url, const std::optional<ByteRange>& range)
{
    RequestSpec spec{.url = url, .headers = job.headers, .range = range, .ifRange = L"", .login = job.login};
    // Pieces often come from another server (a CDN): the cookies and password of the page stay behind.
    keepOnlyForOrigin(spec, job.url);

    return spec;
}

// Keeps the request known to the Download while it is in flight, so a pause cancels it.
class Tracked
{
public:
    Tracked(const MediaJob& job, HttpRequest& request) : m_job(job), m_request(request)
    {
        if (m_job.track) {
            m_job.track(m_request, true);
        }
    }

    ~Tracked()
    {
        if (m_job.track) {
            m_job.track(m_request, false);
        }
    }

    Tracked(const Tracked&) = delete;
    Tracked& operator=(const Tracked&) = delete;
    Tracked(Tracked&&) = delete;
    Tracked& operator=(Tracked&&) = delete;

private:
    const MediaJob& m_job;
    HttpRequest& m_request;
};

struct Fetched
{
    std::string body;
    std::wstring finalUrl;
    std::wstring error;
    bool permanent = false;
};

// One small GET read into memory (playlists and keys), at most `limit` bytes.
Fetched fetchOnce(const MediaJob& job, const std::wstring& url, uint64_t limit)
{
    Fetched result;
    HttpRequest http(*job.session, specFor(job, url, std::nullopt));
    const Tracked tracked(job, http);

    if (!http.send()) {
        result.error = http.lastError();
        return result;
    }

    const uint32_t status = http.status();

    if (status != HTTP_OK && status != HTTP_PARTIAL) {
        result.error = httpError(status);
        result.permanent = isPermanentHttpError(status);

        return result;
    }

    std::vector<uint8_t> buffer(READ_BYTES);

    while (true) {
        const std::optional<uint32_t> received = http.read(buffer.data(), READ_BYTES);

        if (!received) {
            result.error = http.lastError();
            return result;
        }

        if (*received == 0) {
            break;
        }

        if (result.body.size() + *received > limit) {
            result.error = tr("error.mediaList");
            result.permanent = true;

            return result;
        }

        result.body.append(buffer.begin(), buffer.begin() + *received);
    }

    result.finalUrl = http.finalUrl();

    return result;
}

std::optional<Fetched> fetchWithRetry(const MediaJob& job, const std::wstring& url, uint64_t limit, std::wstring& error)
{
    int failures = 0;

    while (!isStopping(job)) {
        Fetched fetched = fetchOnce(job, url, limit);

        if (fetched.error.empty()) {
            return fetched;
        }

        error = fetched.error;
        ++failures;

        if (fetched.permanent || !retryLeft(job, failures) || !waitRetry(job)) {
            return std::nullopt;
        }
    }

    return std::nullopt;
}

// One piece to fetch and the file it goes to.
struct PieceTask
{
    StreamPiece piece;
    std::wstring path;
};

std::wstring pieceName(size_t index)
{
    return std::format(L"{:06}", index) + std::wstring(PIECE_EXTENSION);
}

uint64_t fileSize(const std::wstring& path)
{
    std::error_code error;
    const uintmax_t size = fs::file_size(path, error);

    if (error) {
        return 0;
    }

    return static_cast<uint64_t>(size);
}

bool readWholeFile(const std::wstring& path, std::vector<uint8_t>& data)
{
    FILE* file = nullptr;

    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || file == nullptr) {
        return false;
    }

    const std::unique_ptr<FILE, decltype(&fclose)> closer(file, &fclose);
    data.resize(static_cast<size_t>(fileSize(path)));

    return data.empty() || fread(data.data(), 1, data.size(), file) == data.size();
}

bool writeWholeFile(const std::wstring& path, std::span<const uint8_t> data)
{
    FILE* file = nullptr;

    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || file == nullptr) {
        return false;
    }

    const std::unique_ptr<FILE, decltype(&fclose)> closer(file, &fclose);

    return data.empty() || fwrite(data.data(), 1, data.size(), file) == data.size();
}

// How one try at a piece went: bytes written before it stopped, and why it failed.
struct Attempt
{
    uint64_t written = 0;
    std::wstring problem;
    bool permanent = false;
};

// Fetches the pieces with a few connections at once. Finished pieces stay on disk, so a paused
// download only fetches what is missing.
class PieceRunner
{
public:
    PieceRunner(const MediaJob& job, std::vector<PieceTask> tasks) : m_job(job), m_tasks(std::move(tasks)) {}

    MediaOutcome run()
    {
        countFinished();
        report();

        const int connections = std::clamp(m_job.connections, 1, MAX_PIECE_CONNECTIONS);
        std::vector<std::jthread> workers;
        workers.reserve(static_cast<size_t>(connections));

        for (int worker = 0; worker < connections; ++worker) {
            workers.emplace_back([this] { work(); });
        }

        workers.clear();

        if (m_failed) {
            return failed(error());
        }

        if (isStopping(m_job) || m_finished < m_tasks.size()) {
            return stopped();
        }

        return done(L"");
    }

private:
    void countFinished()
    {
        for (const PieceTask& task : m_tasks) {
            if (!fileExists(task.path)) {
                continue;
            }

            ++m_finished;
            m_finishedBytes += fileSize(task.path);
        }

        m_received = m_finishedBytes.load();
    }

    // The total is a guess from the pieces already done: the lists rarely say how big a piece is.
    void report()
    {
        if (!m_job.progress) {
            return;
        }

        // Many connections report at once: the screen only needs a few updates per second.
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
        const size_t finished = m_finished;
        const int64_t last = m_lastReport;

        if (finished < m_tasks.size() && nowMs - last < REPORT_INTERVAL.count()) {
            return;
        }

        m_lastReport = nowMs;
        std::optional<uint64_t> total;

        if (finished > 0) {
            total = m_finishedBytes / finished * m_tasks.size();
        }

        if (finished == m_tasks.size()) {
            total = m_finishedBytes.load();
        }

        m_job.progress(m_received, total);
    }

    void work()
    {
        while (!m_failed && !isStopping(m_job)) {
            const size_t index = m_next++;

            if (index >= m_tasks.size()) {
                return;
            }

            const PieceTask& task = m_tasks.at(index);

            if (fileExists(task.path)) {
                continue;
            }

            fetchPiece(task);
        }
    }

    void fetchPiece(const PieceTask& task)
    {
        int failures = 0;

        while (!m_failed && !isStopping(m_job)) {
            Attempt attempt;

            if (fetchOnce(task, attempt)) {
                return;
            }

            if (isStopping(m_job)) {
                return;
            }

            ++failures;

            if (attempt.permanent || !retryLeft(m_job, failures) || !waitRetry(m_job)) {
                fail(attempt.problem);
                return;
            }
        }
    }

    bool fetchOnce(const PieceTask& task, Attempt& attempt)
    {
        const std::wstring temp = task.path + std::wstring(TEMP_EXTENSION);
        const bool fetched = download(task.piece, temp, attempt);
        m_received -= attempt.written;

        if (!fetched) {
            DeleteFileW(temp.c_str());
            report();

            return false;
        }

        if (!task.piece.keyUrl.empty() && !decrypt(task.piece, temp, attempt)) {
            DeleteFileW(temp.c_str());
            return false;
        }

        if (MoveFileExW(temp.c_str(), task.path.c_str(), MOVEFILE_REPLACE_EXISTING) == 0) {
            attempt.problem = trf("error.rename", describeSystemError(GetLastError()));
            attempt.permanent = true;

            return false;
        }

        const uint64_t size = fileSize(task.path);
        m_received += size;
        m_finishedBytes += size;
        ++m_finished;
        report();

        return true;
    }

    bool download(const StreamPiece& piece, const std::wstring& temp, Attempt& attempt)
    {
        HttpRequest http(*m_job.session, specFor(m_job, piece.url, piece.range));
        const Tracked tracked(m_job, http);

        if (!http.send()) {
            attempt.problem = http.lastError();
            return false;
        }

        const uint32_t status = http.status();

        if (status != HTTP_OK && status != HTTP_PARTIAL) {
            attempt.problem = httpError(status);
            attempt.permanent = isPermanentHttpError(status);

            return false;
        }

        return saveBody(http, temp, attempt);
    }

    bool saveBody(HttpRequest& http, const std::wstring& temp, Attempt& attempt)
    {
        FILE* file = nullptr;

        if (_wfopen_s(&file, temp.c_str(), L"wb") != 0 || file == nullptr) {
            attempt.problem = trf("error.rename", describeSystemError(GetLastError()));
            attempt.permanent = true;

            return false;
        }

        const std::unique_ptr<FILE, decltype(&fclose)> closer(file, &fclose);

        return copyBody(http, file, attempt);
    }

    bool copyBody(HttpRequest& http, FILE* file, Attempt& attempt)
    {
        std::vector<uint8_t> buffer(READ_BYTES);

        while (!isStopping(m_job)) {
            const std::optional<uint32_t> received = http.read(buffer.data(), READ_BYTES);

            if (!received) {
                attempt.problem = http.lastError();
                return false;
            }

            if (*received == 0) {
                return true;
            }

            if (!m_job.limiter->consume(*received, *m_job.stop) || !m_job.ownLimiter->consume(*received, *m_job.stop)) {
                return false;
            }

            if (fwrite(buffer.data(), 1, *received, file) != *received) {
                attempt.problem = describeSystemError(GetLastError());
                return false;
            }

            attempt.written += *received;
            m_received += *received;
            report();
        }

        return false;
    }

    bool decrypt(const StreamPiece& piece, const std::wstring& temp, Attempt& attempt)
    {
        const std::optional<std::array<uint8_t, 16>> key = keyFor(piece.keyUrl, attempt);

        if (!key) {
            return false;
        }

        std::vector<uint8_t> data;

        if (!readWholeFile(temp, data)) {
            attempt.problem = describeSystemError(GetLastError());
            return false;
        }

        std::array<uint8_t, 16> iv = sequenceIv(piece.sequence);

        if (piece.iv) {
            iv = *piece.iv;
        }

        const std::optional<std::vector<uint8_t>> plain = decryptAes128Cbc(data, *key, iv);

        if (!plain) {
            attempt.problem = tr("error.mediaKey");
            attempt.permanent = true;

            return false;
        }

        return writeWholeFile(temp, *plain);
    }

    // Keys are asked once each: a stream usually uses one key for all its pieces.
    std::optional<std::array<uint8_t, 16>> keyFor(const std::wstring& url, Attempt& attempt)
    {
        const std::scoped_lock lock(m_keyMutex);
        const auto known = m_keys.find(url);

        if (known != m_keys.end()) {
            return known->second;
        }

        const Fetched fetched = dl::fetchOnce(m_job, url, MAX_KEY_BYTES);

        if (!fetched.error.empty()) {
            attempt.problem = fetched.error;
            attempt.permanent = fetched.permanent;

            return std::nullopt;
        }

        if (fetched.body.size() != 16) {
            attempt.problem = tr("error.mediaKey");
            attempt.permanent = true;

            return std::nullopt;
        }

        std::array<uint8_t, 16> key{};
        std::ranges::copy(fetched.body, key.begin());
        m_keys.emplace(url, key);

        return key;
    }

    void fail(const std::wstring& problem)
    {
        {
            const std::scoped_lock lock(m_errorMutex);
            m_error = problem;
        }

        m_failed = true;
    }

    std::wstring error() const
    {
        const std::scoped_lock lock(m_errorMutex);
        return m_error;
    }

    const MediaJob& m_job;
    const std::vector<PieceTask> m_tasks;
    std::atomic<size_t> m_next{0};
    std::atomic<size_t> m_finished{0};
    std::atomic<uint64_t> m_finishedBytes{0};
    std::atomic<uint64_t> m_received{0};
    std::atomic<bool> m_failed{false};
    std::atomic<int64_t> m_lastReport{0};
    mutable std::mutex m_errorMutex;
    std::wstring m_error;
    std::mutex m_keyMutex;
    std::map<std::wstring, std::array<uint8_t, 16>> m_keys;
};

// A track ready to fetch: its pieces in order and the folder they go to.
struct TrackPlan
{
    StreamTrack track;
    std::wstring folder;
    std::wstring joinedPath;
};

std::vector<PieceTask> tasksOf(const TrackPlan& plan)
{
    std::vector<PieceTask> tasks;
    size_t index = 0;

    if (plan.track.init) {
        tasks.push_back(PieceTask{.piece = *plan.track.init, .path = joinPath(plan.folder, pieceName(index))});
        ++index;
    }

    for (const StreamPiece& piece : plan.track.pieces) {
        tasks.push_back(PieceTask{.piece = piece, .path = joinPath(plan.folder, pieceName(index))});
        ++index;
    }

    return tasks;
}

// Puts the pieces of a track one after the other in a single file.
bool joinPieces(const TrackPlan& plan, std::wstring& problem)
{
    FILE* output = nullptr;

    if (_wfopen_s(&output, plan.joinedPath.c_str(), L"wb") != 0 || output == nullptr) {
        problem = describeSystemError(GetLastError());
        return false;
    }

    const std::unique_ptr<FILE, decltype(&fclose)> closer(output, &fclose);
    std::vector<uint8_t> data;

    for (const PieceTask& task : tasksOf(plan)) {
        if (!readWholeFile(task.path, data)) {
            problem = describeSystemError(GetLastError());
            return false;
        }

        if (!data.empty() && fwrite(data.data(), 1, data.size(), output) != data.size()) {
            problem = describeSystemError(GetLastError());
            return false;
        }
    }

    return true;
}

std::wstring trackExtension(const StreamTrack& track, bool audio)
{
    if (!track.fragmentedMp4) {
        return L".ts";
    }

    if (audio) {
        return L".m4a";
    }

    return L".mp4";
}

TrackPlan planFor(const MediaJob& job, StreamTrack track, std::wstring_view name, bool audio)
{
    const std::wstring folder = joinPath(job.workFolder, std::wstring(name));
    const std::wstring extension = trackExtension(track, audio);

    return TrackPlan{.track = std::move(track),
                     .folder = folder,
                     .joinedPath = joinPath(job.workFolder, std::wstring(name) + extension)};
}

// FFmpeg only rewraps (no re-encoding): it is fast and the quality stays the same.
MediaOutcome remux(const MediaJob& job, const std::wstring& ffmpeg, const std::vector<std::wstring>& inputs)
{
    const std::wstring output = joinPath(job.workFolder, std::wstring(OUTPUT_NAME) + L".mp4");
    ToolRun run{.executable = ffmpeg,
                .arguments = {L"-hide_banner", L"-nostdin", L"-y", L"-loglevel", L"error"},
                .workingDirectory = job.workFolder};

    for (const std::wstring& input : inputs) {
        run.arguments.insert(run.arguments.end(), {L"-i", input});
    }

    run.arguments.insert(run.arguments.end(), {L"-map", L"0:v?", L"-map", L"0:a?"});

    if (inputs.size() > 1) {
        run.arguments.insert(run.arguments.end(), {L"-map", L"1:a?"});
    }

    run.arguments.insert(run.arguments.end(), {L"-c", L"copy", L"-movflags", L"+faststart", output});
    const ToolResult result = runTool(run, *job.stop, nullptr);

    if (result.cancelled) {
        return stopped();
    }

    if (!result.started || result.exitCode != 0 || !fileExists(output)) {
        return failed(trf("error.toolFailed", L"FFmpeg", result.lastLines));
    }

    return done(output);
}

// Without FFmpeg a single track is kept as it came; video and audio apart cannot be joined.
MediaOutcome finishTracks(const MediaJob& job, const TrackPlan& video, const std::optional<TrackPlan>& audio)
{
    const std::wstring ffmpeg = findTool(Tool::Ffmpeg, job.ffmpegPath);

    if (ffmpeg.empty() && audio) {
        return failed(trf("error.mediaNeedsFfmpeg", installCommand(Tool::Ffmpeg)));
    }

    if (ffmpeg.empty()) {
        return done(video.joinedPath);
    }

    std::vector<std::wstring> inputs = {video.joinedPath};

    if (audio) {
        inputs.push_back(audio->joinedPath);
    }

    MediaOutcome muxed = remux(job, ffmpeg, inputs);

    // A single track that FFmpeg does not like is still a video that plays.
    if (muxed.kind == MediaOutcome::Kind::Failed && !audio) {
        return done(video.joinedPath);
    }

    return muxed;
}

MediaOutcome fetchTracks(const MediaJob& job, const TrackPlan& video, const std::optional<TrackPlan>& audio)
{
    std::vector<PieceTask> tasks = tasksOf(video);
    std::error_code ignored;
    fs::create_directories(video.folder, ignored);

    if (audio) {
        fs::create_directories(audio->folder, ignored);
        const std::vector<PieceTask> audioTasks = tasksOf(*audio);
        tasks.insert(tasks.end(), audioTasks.begin(), audioTasks.end());
    }

    if (job.downloading) {
        job.downloading();
    }

    PieceRunner runner(job, std::move(tasks));
    MediaOutcome fetched = runner.run();

    if (fetched.kind != MediaOutcome::Kind::Done) {
        return fetched;
    }

    std::wstring problem;

    if (!joinPieces(video, problem) || (audio && !joinPieces(*audio, problem))) {
        return failed(problem);
    }

    return finishTracks(job, video, audio);
}

std::optional<MediaOutcome> refuseTrack(const StreamTrack& track)
{
    if (track.drm) {
        return failed(tr("error.mediaDrm"));
    }

    if (track.isLive) {
        return failed(tr("error.mediaLive"));
    }

    if (track.pieces.empty()) {
        return failed(tr("error.mediaEmpty"));
    }

    return std::nullopt;
}

const StreamVariant* chooseVariant(const StreamInfo& info, const std::wstring& quality)
{
    for (const StreamVariant& variant : info.variants) {
        if (!quality.empty() && (variant.url == quality || variant.id == quality)) {
            return &variant;
        }
    }

    if (info.variants.empty()) {
        return nullptr;
    }

    return &info.variants.front();
}

// The audio the user chose, or the default one of the variant's group, or the best one.
const StreamAudio* chooseAudio(const StreamInfo& info, const std::wstring& group, const std::wstring& wanted)
{
    const StreamAudio* chosen = nullptr;

    for (const StreamAudio& audio : info.audios) {
        if (audio.url.empty() && audio.id.empty()) {
            continue;
        }

        if (!group.empty() && audio.groupId != group) {
            continue;
        }

        if (!wanted.empty() && (audio.url == wanted || audio.id == wanted)) {
            return &audio;
        }

        if (chosen == nullptr || (audio.isDefault && !chosen->isDefault) || audio.bandwidth > chosen->bandwidth) {
            chosen = &audio;
        }
    }

    return chosen;
}

std::optional<StreamTrack> hlsTrack(const MediaJob& job, const std::wstring& url, std::wstring& problem)
{
    const std::optional<Fetched> list = fetchWithRetry(job, url, MAX_LIST_BYTES, problem);

    if (!list) {
        return std::nullopt;
    }

    return parseHlsMedia(list->body, list->finalUrl);
}

MediaOutcome fetchHls(const MediaJob& job)
{
    std::wstring problem;
    const std::optional<Fetched> first = fetchWithRetry(job, job.url, MAX_LIST_BYTES, problem);

    if (!first) {
        return failed(problem);
    }

    if (!isHlsText(first->body)) {
        return failed(tr("error.mediaList"));
    }

    if (!isHlsMaster(first->body)) {
        const StreamTrack track = parseHlsMedia(first->body, first->finalUrl);
        const std::optional<MediaOutcome> refused = refuseTrack(track);

        if (refused) {
            return *refused;
        }

        return fetchTracks(job, planFor(job, track, L"video", false), std::nullopt);
    }

    const StreamInfo info = parseHlsMaster(first->body, first->finalUrl);

    if (info.drm) {
        return failed(tr("error.mediaDrm"));
    }

    const StreamVariant* variant = chooseVariant(info, job.quality);

    if (variant == nullptr) {
        return failed(tr("error.mediaEmpty"));
    }

    const std::optional<StreamTrack> video = hlsTrack(job, variant->url, problem);

    if (!video) {
        return failed(problem);
    }

    const std::optional<MediaOutcome> refused = refuseTrack(*video);

    if (refused) {
        return *refused;
    }

    std::optional<TrackPlan> audioPlan;
    const StreamAudio* audio = nullptr;

    if (!variant->audioGroup.empty()) {
        audio = chooseAudio(info, variant->audioGroup, job.audio);
    }

    if (audio != nullptr && !audio->url.empty()) {
        const std::optional<StreamTrack> audioTrack = hlsTrack(job, audio->url, problem);

        if (!audioTrack) {
            return failed(problem);
        }

        audioPlan = planFor(job, *audioTrack, L"audio", true);
    }

    return fetchTracks(job, planFor(job, *video, L"video", false), audioPlan);
}

MediaOutcome fetchDash(const MediaJob& job)
{
    std::wstring problem;
    const std::optional<Fetched> manifest = fetchWithRetry(job, job.url, MAX_LIST_BYTES, problem);

    if (!manifest) {
        return failed(problem);
    }

    const StreamInfo info = parseDashManifest(manifest->body, manifest->finalUrl);

    if (info.drm) {
        return failed(tr("error.mediaDrm"));
    }

    if (info.isLive) {
        return failed(tr("error.mediaLive"));
    }

    const StreamVariant* variant = chooseVariant(info, job.quality);
    std::optional<TrackPlan> audioPlan;
    const StreamAudio* audio = chooseAudio(info, L"", job.audio);

    if (audio != nullptr) {
        audioPlan = planFor(job, dashTrack(manifest->body, manifest->finalUrl, audio->id), L"audio", true);
    }

    // Some manifests only carry audio (podcasts, music): then the audio is the file.
    if (variant == nullptr && audioPlan) {
        return fetchTracks(job, *audioPlan, std::nullopt);
    }

    if (variant == nullptr) {
        return failed(tr("error.mediaEmpty"));
    }

    const StreamTrack video = dashTrack(manifest->body, manifest->finalUrl, variant->id);
    const std::optional<MediaOutcome> refused = refuseTrack(video);

    if (refused) {
        return *refused;
    }

    return fetchTracks(job, planFor(job, video, L"video", false), audioPlan);
}

// --- Sites read by yt-dlp -------------------------------------------------------------------------

std::wstring headerValue(const std::vector<std::wstring>& headers, std::wstring_view name)
{
    const std::wstring prefix = toLower(name) + L":";

    for (const std::wstring& header : headers) {
        if (startsWith(toLower(header), prefix)) {
            return trim(std::wstring_view(header).substr(prefix.size()));
        }
    }

    return L"";
}

std::wstring hostOf(const std::wstring& url)
{
    const std::wstring origin = urlOrigin(url);
    const size_t scheme = origin.find(L"://");

    if (scheme == std::wstring::npos) {
        return L"";
    }

    std::wstring host = origin.substr(scheme + 3);
    const size_t port = host.find(L':');

    if (port != std::wstring::npos) {
        host.resize(port);
    }

    return host;
}

// The cookies the browser sent, in the Netscape file yt-dlp reads. Signed-in sites (and YouTube's
// "confirm you are not a bot") need them. The file is deleted as soon as yt-dlp ends.
std::wstring writeCookieFile(const MediaJob& job)
{
    const std::wstring cookies = headerValue(job.headers, L"Cookie");
    const std::wstring host = hostOf(job.url);

    if (cookies.empty() || host.empty()) {
        return L"";
    }

    std::wstring domain = host;

    for (const std::wstring_view prefix : {std::wstring_view(L"www."), std::wstring_view(L"m.")}) {
        if (startsWith(domain, prefix)) {
            domain = domain.substr(prefix.size());
        }
    }

    std::string text = "# Netscape HTTP Cookie File\n";
    size_t start = 0;

    while (start < cookies.size()) {
        const size_t end = std::min(cookies.find(L';', start), cookies.size());
        const std::wstring pair = trim(std::wstring_view(cookies).substr(start, end - start));
        const size_t equals = pair.find(L'=');
        start = end + 1;

        if (equals == std::wstring::npos || equals == 0) {
            continue;
        }

        text +=
            toUtf8(L"." + domain + L"\tTRUE\t/\tTRUE\t0\t" + pair.substr(0, equals) + L"\t" + pair.substr(equals + 1)) +
            "\n";
    }

    std::wstring path = joinPath(job.workFolder, std::wstring(COOKIE_FILE));
    const std::vector<uint8_t> bytes(text.begin(), text.end());

    if (!writeWholeFile(path, bytes)) {
        return L"";
    }

    return path;
}

// "bv*+ba/b" with the height limit or audio only that the capture window offered.
std::wstring formatFor(const std::wstring& quality, bool canMerge)
{
    if (quality == L"audio") {
        return L"ba[ext=m4a]/ba/b";
    }

    const std::optional<uint64_t> height = parseUnsigned(quality);

    if (height && canMerge) {
        const std::wstring limit = std::format(L"[height<={}]", *height);
        return L"bv*" + limit + L"+ba/b" + limit + L"/bv*+ba/b";
    }

    if (height) {
        return std::format(L"b[height<={}]/b", *height);
    }

    if (canMerge) {
        return L"bv*+ba/b";
    }

    return L"b";
}

// yt-dlp fetches video and audio one after the other: the progress adds them up.
class SiteProgress
{
public:
    explicit SiteProgress(const MediaJob& job) : m_job(&job) {}

    void line(const std::wstring& text)
    {
        if (startsWith(text, FILE_MARK)) {
            m_output = trim(std::wstring_view(text).substr(FILE_MARK.size()));
            return;
        }

        if (!startsWith(text, PROGRESS_MARK)) {
            return;
        }

        std::vector<std::wstring> fields;
        size_t start = PROGRESS_MARK.size();

        while (start <= text.size() && fields.size() < 3) {
            const size_t end = std::min(text.find(L' ', start), text.size());
            fields.push_back(text.substr(start, end - start));
            start = end + 1;
        }

        if (fields.size() < 3) {
            return;
        }

        update(numberOf(fields.at(0)), numberOf(fields.at(1)), numberOf(fields.at(2)));
    }

    [[nodiscard]] std::wstring output() const { return m_output; }

private:
    static std::optional<uint64_t> numberOf(const std::wstring& field)
    {
        if (field == NOT_AVAILABLE) {
            return std::nullopt;
        }

        const size_t dot = field.find(L'.');

        return parseUnsigned(field.substr(0, dot));
    }

    void update(std::optional<uint64_t> downloaded, std::optional<uint64_t> total, std::optional<uint64_t> estimate)
    {
        if (!downloaded || !m_job->progress) {
            return;
        }

        // A smaller count means the next file (the audio) started.
        if (*downloaded < m_lastDownloaded) {
            m_base += m_lastTotal;
        }

        m_lastDownloaded = *downloaded;
        m_lastTotal = total.value_or(estimate.value_or(*downloaded));
        m_job->progress(m_base + *downloaded, m_base + m_lastTotal);
    }

    const MediaJob* m_job;
    std::wstring m_output;
    uint64_t m_base = 0;
    uint64_t m_lastDownloaded = 0;
    uint64_t m_lastTotal = 0;
};

std::wstring errorLines(const std::wstring& lines)
{
    std::wstring errors;
    size_t start = 0;

    while (start < lines.size()) {
        const size_t end = std::min(lines.find(L'\n', start), lines.size());
        const std::wstring line = lines.substr(start, end - start);
        start = end + 1;

        if (startsWith(line, L"ERROR:")) {
            errors = trim(std::wstring_view(line).substr(6));
        }
    }

    if (errors.empty()) {
        return lines;
    }

    return errors;
}

MediaOutcome fetchSite(const MediaJob& job)
{
    const std::wstring ytDlp = findTool(Tool::YtDlp, job.ytDlpPath);

    if (ytDlp.empty()) {
        return failed(trf("error.toolMissing", L"yt-dlp", installCommand(Tool::YtDlp)));
    }

    std::error_code ignored;
    fs::create_directories(job.workFolder, ignored);
    const std::wstring ffmpeg = findTool(Tool::Ffmpeg, job.ffmpegPath);
    ToolRun run{.executable = ytDlp,
                .arguments = {L"--newline",
                              L"--no-playlist",
                              L"--no-colors",
                              L"--no-mtime",
                              L"--progress",
                              L"--no-simulate",
                              L"--ignore-config",
                              L"--no-update",
                              L"-N",
                              L"4",
                              L"-P",
                              job.workFolder,
                              L"-o",
                              L"%(title).150B.%(ext)s",
                              L"--progress-template",
                              std::wstring(PROGRESS_TEMPLATE),
                              L"--print",
                              L"after_move:@@FILE %(filepath)s",
                              L"-f",
                              formatFor(job.quality, !ffmpeg.empty())},
                .workingDirectory = job.workFolder};

    if (!ffmpeg.empty()) {
        run.arguments.insert(run.arguments.end(), {L"--ffmpeg-location", ffmpeg, L"--merge-output-format", L"mp4",
                                                   L"-S", L"res,fps,vcodec:h264,acodec:m4a"});
    }

    const std::wstring userAgent = headerValue(job.headers, L"User-Agent");

    if (!userAgent.empty()) {
        run.arguments.insert(run.arguments.end(), {L"--user-agent", userAgent});
    }

    const std::wstring referrer = headerValue(job.headers, L"Referer");

    if (!referrer.empty()) {
        run.arguments.insert(run.arguments.end(), {L"--referer", referrer});
    }

    const std::wstring cookieFile = writeCookieFile(job);

    if (!cookieFile.empty()) {
        run.arguments.insert(run.arguments.end(), {L"--cookies", cookieFile});
    }

    // "--" ends the options: a link can never be read as one.
    run.arguments.insert(run.arguments.end(), {L"--", job.url});

    if (job.downloading) {
        job.downloading();
    }

    SiteProgress progress(job);
    const ToolResult result = runTool(run, *job.stop, [&progress](const std::wstring& line) { progress.line(line); });

    if (!cookieFile.empty()) {
        DeleteFileW(cookieFile.c_str());
    }

    if (result.cancelled || isStopping(job)) {
        return stopped();
    }

    if (!result.started) {
        return failed(trf("error.toolFailed", L"yt-dlp", result.lastLines));
    }

    if (result.exitCode != 0 || progress.output().empty() || !fileExists(progress.output())) {
        return failed(trf("error.toolFailed", L"yt-dlp", errorLines(result.lastLines)));
    }

    return done(progress.output());
}

// --- Before the download: the qualities to offer ---------------------------------------------------

void addChoice(MediaDetails& details, const std::wstring& label, const std::wstring& value)
{
    for (const MediaChoice& choice : details.qualities) {
        if (choice.label == label) {
            return;
        }
    }

    details.qualities.push_back(MediaChoice{.label = label, .value = value});
}

std::optional<uint64_t> wholeSeconds(double seconds)
{
    if (seconds <= 0) {
        return std::nullopt;
    }

    return static_cast<uint64_t>(std::llround(seconds));
}

MediaDetails inspectHls(const MediaJob& job)
{
    MediaDetails details;
    std::wstring problem;
    const std::optional<Fetched> first = fetchWithRetry(job, job.url, MAX_LIST_BYTES, problem);

    if (!first || !isHlsText(first->body)) {
        details.error = problem;
        return details;
    }

    if (!isHlsMaster(first->body)) {
        const StreamTrack track = parseHlsMedia(first->body, first->finalUrl);
        details.drm = track.drm;
        details.live = track.isLive;
        details.seconds = wholeSeconds(track.durationSeconds);
        addChoice(details, tr("media.original"), L"");

        return details;
    }

    const StreamInfo info = parseHlsMaster(first->body, first->finalUrl);
    details.drm = info.drm;
    details.live = info.isLive;

    for (const StreamVariant& variant : info.variants) {
        addChoice(details, variantLabel(variant), variant.url);
    }

    // The duration comes from the best variant's own list (one more small request).
    if (!info.variants.empty() && !details.drm) {
        const std::optional<StreamTrack> best = hlsTrack(job, info.variants.front().url, problem);

        if (best) {
            details.seconds = wholeSeconds(best->durationSeconds);
            details.drm = best->drm;
            details.live = best->isLive;
        }
    }

    return details;
}

MediaDetails inspectDash(const MediaJob& job)
{
    MediaDetails details;
    std::wstring problem;
    const std::optional<Fetched> manifest = fetchWithRetry(job, job.url, MAX_LIST_BYTES, problem);

    if (!manifest) {
        details.error = problem;
        return details;
    }

    const StreamInfo info = parseDashManifest(manifest->body, manifest->finalUrl);
    details.drm = info.drm;
    details.live = info.isLive;

    for (const StreamVariant& variant : info.variants) {
        addChoice(details, variantLabel(variant), variant.id);
    }

    if (!info.variants.empty()) {
        const StreamTrack best = dashTrack(manifest->body, manifest->finalUrl, info.variants.front().id);
        details.seconds = wholeSeconds(best.durationSeconds);
    }

    if (info.variants.empty() && !info.audios.empty()) {
        addChoice(details, tr("media.audioOnly"), L"");
    }

    return details;
}

// "[None, 144, 360, 720, 1080]" (what yt-dlp prints for formats.:.height) to the heights, best first.
std::vector<uint64_t> heightsOf(const std::wstring& line)
{
    std::vector<uint64_t> heights;
    std::wstring digits;

    const auto take = [&heights, &digits] {
        const std::optional<uint64_t> height = parseUnsigned(digits);
        digits.clear();

        if (height && *height > 0 && std::ranges::find(heights, *height) == heights.end()) {
            heights.push_back(*height);
        }
    };

    for (const wchar_t character : line) {
        if (character >= L'0' && character <= L'9') {
            digits.push_back(character);
            continue;
        }

        take();
    }

    take();
    std::ranges::sort(heights, std::greater<>());

    return heights;
}

MediaDetails inspectSite(const MediaJob& job)
{
    MediaDetails details;
    const std::wstring ytDlp = findTool(Tool::YtDlp, job.ytDlpPath);

    if (ytDlp.empty()) {
        details.error = trf("error.toolMissing", L"yt-dlp", installCommand(Tool::YtDlp));
        return details;
    }

    std::error_code ignored;
    fs::create_directories(job.workFolder, ignored);
    ToolRun run{.executable = ytDlp,
                .arguments = {L"--skip-download", L"--no-playlist", L"--no-colors", L"--ignore-config", L"--no-update",
                              L"--no-warnings", L"--print", L"@@TITLE %(title)s", L"--print", L"@@SECONDS %(duration)s",
                              L"--print", L"@@HEIGHTS %(formats.:.height)s"},
                .workingDirectory = job.workFolder};
    const std::wstring cookieFile = writeCookieFile(job);

    if (!cookieFile.empty()) {
        run.arguments.insert(run.arguments.end(), {L"--cookies", cookieFile});
    }

    run.arguments.insert(run.arguments.end(), {L"--", job.url});
    std::vector<uint64_t> heights;

    const ToolResult result = runTool(run, *job.stop, [&details, &heights](const std::wstring& line) {
        if (startsWith(line, L"@@TITLE ")) {
            details.title = line.substr(8);
            return;
        }

        if (startsWith(line, L"@@SECONDS ")) {
            details.seconds = parseUnsigned(line.substr(10, line.find(L'.') - std::min(line.find(L'.'), size_t{10})));
            return;
        }

        if (startsWith(line, L"@@HEIGHTS ")) {
            heights = heightsOf(line.substr(10));
        }
    });

    if (!cookieFile.empty()) {
        DeleteFileW(cookieFile.c_str());
    }

    removeWorkFolder(job.workFolder);

    if (result.cancelled) {
        return details;
    }

    if (result.exitCode != 0 || details.title.empty()) {
        details.error = trf("error.toolFailed", L"yt-dlp", errorLines(result.lastLines));
        return details;
    }

    addChoice(details, tr("media.best"), L"");

    for (const uint64_t height : heights) {
        addChoice(details, std::format(L"{}p", height), std::to_wstring(height));
    }

    addChoice(details, tr("media.audioOnly"), L"audio");

    return details;
}

// yt-dlp needs a folder for the cookie file: a fresh one in the temp folder, deleted at the end.
std::wstring inspectionFolder()
{
    std::wstring temp(MAX_PATH, L'\0');
    temp.resize(GetTempPathW(static_cast<DWORD>(temp.size()), temp.data()));

    return joinPath(temp, std::format(L"Downloader-{}-{}", GetCurrentProcessId(), GetTickCount64()));
}

} // namespace

MediaDetails inspectMedia(const HttpSession& session, const MediaQuery& query, const std::atomic<bool>& cancelled)
{
    RateLimiter unlimited;
    MediaJob job;
    job.session = &session;
    job.kind = query.kind;
    job.url = query.url;
    job.headers = query.headers;
    job.ytDlpPath = query.ytDlpPath;
    job.retryAttempts = 1;
    job.limiter = &unlimited;
    job.ownLimiter = &unlimited;
    job.stop = &cancelled;
    job.workFolder = inspectionFolder();

    if (query.kind == MediaKind::Site) {
        return inspectSite(job);
    }

    if (query.kind == MediaKind::Dash) {
        return inspectDash(job);
    }

    return inspectHls(job);
}

MediaOutcome fetchMedia(const MediaJob& job)
{
    if (job.session == nullptr || job.stop == nullptr || job.limiter == nullptr || job.ownLimiter == nullptr) {
        return failed(tr("error.noSession"));
    }

    std::error_code ignored;
    fs::create_directories(job.workFolder, ignored);

    if (job.kind == MediaKind::Site) {
        return fetchSite(job);
    }

    if (job.kind == MediaKind::Dash) {
        return fetchDash(job);
    }

    return fetchHls(job);
}

void removeWorkFolder(const std::wstring& folder)
{
    if (folder.empty()) {
        return;
    }

    std::error_code ignored;
    fs::remove_all(folder, ignored);
}

} // namespace dl
