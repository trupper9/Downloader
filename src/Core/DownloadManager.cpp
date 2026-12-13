#include "DownloadManager.h"

#include <algorithm>
#include <array>
#include <exception>
#include <functional>
#include <map>

#include <shlobj.h>

#include "Localization.h"
#include "PartFile.h"
#include "Secrets.h"
#include "StateFile.h"
#include "Text.h"

#pragma comment(lib, "shell32.lib")

namespace dl {

namespace {

constexpr std::wstring_view LIST_FILE = L"downloads.txt";
constexpr std::wstring_view SETTINGS_FILE = L"settings.txt";
constexpr std::wstring_view ITEM_KEY = L"item";
constexpr std::wstring_view USER_AGENT_HEADER = L"user-agent:";
constexpr std::wstring_view SECRET_HEADER_KEY = L"header-secret";

// Cookie and Authorization open the user's account on the site: on disk, only encrypted (DPAPI).
constexpr std::array<std::wstring_view, 2> SECRET_HEADERS = {L"cookie:", L"authorization:"};

bool isSecretHeader(const std::wstring& header)
{
    const std::wstring lower = toLower(header);
    return std::ranges::any_of(SECRET_HEADERS, [&lower](std::wstring_view name) { return lower.starts_with(name); });
}

void addSecretHeader(DownloadRequest& request, const std::wstring& stored)
{
    const std::wstring header = unprotectSecret(stored);

    if (!header.empty()) {
        request.headers.push_back(header);
    }
}

constexpr int MIN_RETRY_SECONDS = 1;

// An item as saved in downloads.txt.
struct SavedItem
{
    uint64_t id = 0;
    DownloadRequest request;
    DownloadStatus status = DownloadStatus::Queued;
    std::wstring filePath;
    uint64_t size = 0;
    std::wstring error;
};

using ItemField = std::function<void(SavedItem&, const std::wstring&)>;

int toInt(const std::wstring& value, int fallback)
{
    return static_cast<int>(parseUnsigned(value).value_or(static_cast<uint64_t>(fallback)));
}

const std::map<std::wstring, ItemField>& itemFields()
{
    static const std::map<std::wstring, ItemField> fields = {
        {L"url", [](SavedItem& item, const std::wstring& value) { item.request.url = value; }},
        {L"directory", [](SavedItem& item, const std::wstring& value) { item.request.directory = value; }},
        {L"file", [](SavedItem& item, const std::wstring& value) { item.request.fileName = value; }},
        {L"header", [](SavedItem& item, const std::wstring& value) { item.request.headers.push_back(value); }},
        {std::wstring(SECRET_HEADER_KEY),
         [](SavedItem& item, const std::wstring& value) { addSecretHeader(item.request, value); }},
        {L"category", [](SavedItem& item, const std::wstring& value) { item.request.category = value; }},
        {L"parts", [](SavedItem& item, const std::wstring& value) { item.request.partDirectory = value; }},
        {L"overwrite", [](SavedItem& item, const std::wstring& value) { item.request.overwrite = value == L"1"; }},
        {L"speed-limit", [](SavedItem& item,
                            const std::wstring& value) { item.request.speedLimit = parseUnsigned(value).value_or(0); }},
        {L"connections",
         [](SavedItem& item, const std::wstring& value) {
             item.request.maxConnections = toInt(value, DEFAULT_CONNECTIONS);
         }},
        {L"status",
         [](SavedItem& item, const std::wstring& value) {
             item.status = statusFromKey(value).value_or(DownloadStatus::Paused);
         }},
        {L"path", [](SavedItem& item, const std::wstring& value) { item.filePath = value; }},
        {L"size", [](SavedItem& item, const std::wstring& value) { item.size = parseUnsigned(value).value_or(0); }},
        {L"error", [](SavedItem& item, const std::wstring& value) { item.error = value; }},
        {L"media",
         [](SavedItem& item, const std::wstring& value) {
             item.request.media = mediaFromKey(value).value_or(MediaKind::File);
         }},
        {L"quality", [](SavedItem& item, const std::wstring& value) { item.request.quality = value; }},
        {L"audio", [](SavedItem& item, const std::wstring& value) { item.request.audio = value; }},
    };

    return fields;
}

std::vector<SavedItem> parseItems(const KeyValueLines& lines)
{
    std::vector<SavedItem> items;

    for (const auto& [key, value] : lines) {
        if (key == ITEM_KEY) {
            items.push_back(SavedItem{.id = parseUnsigned(value).value_or(0)});
            continue;
        }

        const auto field = itemFields().find(key);

        if (items.empty() || field == itemFields().end()) {
            continue;
        }

        field->second(items.back(), value);
    }

    return items;
}

std::wstring flagText(bool value)
{
    if (value) {
        return L"1";
    }

    return L"0";
}

void appendItem(KeyValueLines& lines, uint64_t id, const DownloadRequest& request, const DownloadProgress& progress)
{
    lines.emplace_back(std::wstring(ITEM_KEY), std::to_wstring(id));
    lines.emplace_back(L"url", request.url);
    lines.emplace_back(L"directory", request.directory);
    lines.emplace_back(L"file", request.fileName);

    for (const std::wstring& header : request.headers) {
        if (isSecretHeader(header)) {
            lines.emplace_back(std::wstring(SECRET_HEADER_KEY), protectSecret(header));
            continue;
        }

        lines.emplace_back(L"header", header);
    }

    lines.emplace_back(L"category", request.category);
    lines.emplace_back(L"parts", request.partDirectory);
    lines.emplace_back(L"overwrite", flagText(request.overwrite));
    lines.emplace_back(L"speed-limit", std::to_wstring(request.speedLimit));
    lines.emplace_back(L"connections", std::to_wstring(request.maxConnections));
    lines.emplace_back(L"status", statusKey(progress.status));
    lines.emplace_back(L"path", progress.filePath);
    lines.emplace_back(L"size", std::to_wstring(progress.totalBytes.value_or(0)));
    lines.emplace_back(L"error", progress.error);

    if (request.media != MediaKind::File) {
        lines.emplace_back(L"media", mediaKey(request.media));
        lines.emplace_back(L"quality", request.quality);
        lines.emplace_back(L"audio", request.audio);
    }
}

void restoreItem(Download& download, const SavedItem& saved)
{
    if (saved.status == DownloadStatus::Completed) {
        download.markCompleted(saved.filePath, saved.size);
        return;
    }

    download.restoreSavedProgress();

    // Queued or downloading items go back to the queue (first status); the rest stays as it was.
    if (saved.status == DownloadStatus::Paused || saved.status == DownloadStatus::Failed) {
        download.restoreIdleStatus(saved.status, saved.error);
    }
}

bool isFinishedTurn(DownloadStatus status)
{
    return !isActive(status) && status != DownloadStatus::Queued;
}

bool hasUserAgent(const std::vector<std::wstring>& headers)
{
    return std::ranges::any_of(
        headers, [](const std::wstring& header) { return startsWith(toLower(header), USER_AGENT_HEADER); });
}

ProxyConfig proxyFrom(const Settings& settings)
{
    const std::wstring address = settings.proxyHost + L":" + std::to_wstring(settings.proxyPort);

    switch (settings.proxyMode) {
    case ProxyMode::System:
        return ProxyConfig{.kind = ProxyConfig::Kind::System, .server = L""};
    case ProxyMode::None:
        return ProxyConfig{.kind = ProxyConfig::Kind::Direct, .server = L""};
    case ProxyMode::Http:
        return ProxyConfig{.kind = ProxyConfig::Kind::Named, .server = L"http=" + address + L";https=" + address};
    case ProxyMode::Socks:
        return ProxyConfig{.kind = ProxyConfig::Kind::Named, .server = L"socks=" + address};
    }

    return ProxyConfig{};
}

bool sameNetwork(const Settings& left, const Settings& right)
{
    return left.proxyMode == right.proxyMode && left.proxyHost == right.proxyHost && left.proxyPort == right.proxyPort;
}

Settings normalized(Settings settings)
{
    settings.maxConcurrent = std::clamp(settings.maxConcurrent, MIN_CONCURRENT, MAX_CONCURRENT);
    settings.connectionsPerDownload = std::clamp(settings.connectionsPerDownload, 1, MAX_CONNECTIONS);
    settings.retrySeconds = std::max(settings.retrySeconds, MIN_RETRY_SECONDS);

    for (ServerConnections& server : settings.serverConnections) {
        server.connections = std::clamp(server.connections, 1, MAX_CONNECTIONS);
    }

    return settings;
}

} // namespace

DownloadManager::DownloadManager(std::wstring dataDirectory, Listener listener)
    : m_dataDirectory(std::move(dataDirectory)), m_listener(std::move(listener)), m_settings(defaultSettings())
{
    SHCreateDirectoryExW(nullptr, m_dataDirectory.c_str(), nullptr);
    rebuildSession();
}

DownloadManager::~DownloadManager()
{
    // A destructor must not throw: a failure here only loses what could not be saved.
    try {
        shutDown();
    } catch (const std::exception&) {
        return;
    }
}

void DownloadManager::shutDown()
{
    // The list is saved before stopping, so active downloads go back to the queue
    // the next time the app opens instead of showing as "paused".
    saveList();
    m_shuttingDown = true;

    for (const std::shared_ptr<Download>& download : all()) {
        download->stop();
    }

    const std::scoped_lock lock(m_mutex);
    m_items.clear();
}

void DownloadManager::load()
{
    {
        const std::scoped_lock lock(m_mutex);
        m_settings = normalized(loadSettings(settingsPath()));
    }

    rebuildSession();
    applyLimits();
    loadList();
    schedule();
}

uint64_t DownloadManager::add(const NewDownload& download)
{
    DownloadRequest request;
    request.url = download.url;
    request.directory = download.directory;
    request.headers = download.headers;
    request.category = download.category;
    request.overwrite = download.overwrite;
    request.media = download.media;
    request.quality = download.quality;
    request.audio = download.audio;

    if (!download.fileName.empty()) {
        request.fileName = sanitizeFileName(download.fileName);
    }

    // A video has no name from the server: the work folder and the final file need one from the start.
    if (request.media != MediaKind::File && request.fileName.empty()) {
        request.fileName = std::wstring(DEFAULT_VIDEO_NAME);
    }

    if (request.category.empty()) {
        request.category = categoryOf(request.fileName);
    }

    uint64_t id = 0;
    {
        const std::scoped_lock lock(m_mutex);
        id = m_nextId;
        ++m_nextId;
        request.maxConnections = connectionsFor(m_settings, request.url);
        request.partDirectory = m_settings.tempDirectory;

        if (request.directory.empty()) {
            request.directory = directoryFor(m_settings, request.category);
        }

        if (!download.fromBrowser && !hasUserAgent(request.headers) && !m_settings.manualUserAgent.empty()) {
            request.headers.push_back(L"User-Agent: " + m_settings.manualUserAgent);
        }
    }

    const std::shared_ptr<Download> created = createDownload(id, request);

    if (!download.startNow) {
        created->restoreIdleStatus(DownloadStatus::Paused, L"");
    }

    {
        const std::scoped_lock lock(m_mutex);
        m_items.push_back(Item{.id = id, .download = created, .savedStatus = created->progress().status});
    }

    if (m_listener) {
        m_listener(id, created->progress());
    }

    saveList();
    schedule();

    return id;
}

void DownloadManager::pause(uint64_t id)
{
    const std::shared_ptr<Download> download = find(id);

    if (!download) {
        return;
    }

    download->pause();
}

void DownloadManager::setSpeedLimit(uint64_t id, uint64_t bytesPerSecond)
{
    const std::shared_ptr<Download> download = find(id);

    if (!download) {
        return;
    }

    download->setSpeedLimit(bytesPerSecond);
    saveList();
}

void DownloadManager::resume(uint64_t id)
{
    const std::shared_ptr<Download> download = find(id);

    if (!download) {
        return;
    }

    download->markQueued();
    schedule();
}

void DownloadManager::remove(uint64_t id, bool deleteFiles)
{
    std::shared_ptr<Download> download;
    {
        const std::scoped_lock lock(m_mutex);
        const auto found = std::ranges::find_if(m_items, [id](const Item& item) { return item.id == id; });

        if (found == m_items.end()) {
            return;
        }

        download = found->download;
        m_items.erase(found);
    }

    download->stop();

    if (deleteFiles) {
        download->discardPartialFiles();
        const DownloadProgress progress = download->progress();

        if (progress.status == DownloadStatus::Completed && !progress.filePath.empty()) {
            DeleteFileW(progress.filePath.c_str());
        }
    }

    saveList();
    schedule();
}

void DownloadManager::pauseAll()
{
    for (const std::shared_ptr<Download>& download : all()) {
        download->pause();
    }
}

void DownloadManager::resumeAll()
{
    for (const std::shared_ptr<Download>& download : all()) {
        const DownloadStatus status = download->progress().status;

        if (status == DownloadStatus::Paused || status == DownloadStatus::Failed) {
            download->markQueued();
        }
    }

    schedule();
}

std::vector<DownloadEntry> DownloadManager::entries() const
{
    std::vector<DownloadEntry> result;
    const std::scoped_lock lock(m_mutex);
    result.reserve(m_items.size());

    for (const Item& item : m_items) {
        result.push_back(
            DownloadEntry{.id = item.id, .request = item.download->request(), .progress = item.download->progress()});
    }

    return result;
}

std::optional<DownloadEntry> DownloadManager::entry(uint64_t id) const
{
    const std::shared_ptr<Download> download = find(id);

    if (!download) {
        return std::nullopt;
    }

    return DownloadEntry{.id = id, .request = download->request(), .progress = download->progress()};
}

std::optional<uint64_t> DownloadManager::findByUrl(const std::wstring& url) const
{
    const std::scoped_lock lock(m_mutex);
    const auto found =
        std::ranges::find_if(m_items, [&url](const Item& item) { return item.download->request().url == url; });

    if (found == m_items.end()) {
        return std::nullopt;
    }

    return found->id;
}

Settings DownloadManager::settings() const
{
    const std::scoped_lock lock(m_mutex);
    return m_settings;
}

void DownloadManager::applySettings(const Settings& settings)
{
    bool networkChanged = false;
    {
        const std::scoped_lock lock(m_mutex);
        networkChanged = !sameNetwork(m_settings, settings);
        m_settings = normalized(settings);
    }

    if (networkChanged) {
        rebuildSession();
    }

    applyLimits();
    applyConnections();
    saveSettings(settingsPath(), this->settings());
    schedule();
}

std::optional<RateLimiter::Clock::time_point> DownloadManager::quotaBlockedUntil() const
{
    return m_limiter.quotaBlockedUntil();
}

std::wstring DownloadManager::categoryOf(const std::wstring& fileName) const
{
    const std::optional<Category> category = categoryFor(settings(), fileName);

    if (!category) {
        return std::wstring(GENERAL_CATEGORY);
    }

    return category->name;
}

std::shared_ptr<Download> DownloadManager::createDownload(uint64_t id, const DownloadRequest& request)
{
    return std::make_shared<Download>(m_limiter, request,
                                      [this, id](const DownloadProgress& progress) { onProgress(id, progress); });
}

// Read on every start: settings changes apply to resumed downloads too.
DownloadTuning DownloadManager::tuningFor(const DownloadRequest& request) const
{
    const std::scoped_lock lock(m_mutex);
    DownloadTuning tuning;
    tuning.session = m_session;
    tuning.maxConnections = connectionsFor(m_settings, request.url);
    tuning.retryAttempts = m_settings.retryAttempts;
    tuning.retryDelay = std::chrono::seconds(m_settings.retrySeconds);
    tuning.useServerTime = m_settings.useServerTime;
    tuning.ffmpegPath = m_settings.ffmpegPath;
    tuning.ytDlpPath = m_settings.ytDlpPath;
    const std::optional<SiteLogin> login = loginFor(m_settings, request.url);

    if (login) {
        tuning.login = Credentials{.user = login->user, .password = login->password};
    }

    return tuning;
}

// Running downloads keep the old session (shared_ptr); the next ones use the new one.
void DownloadManager::rebuildSession()
{
    const Settings current = settings();
    auto session = std::make_shared<const HttpSession>(std::wstring(DEFAULT_USER_AGENT), proxyFrom(current));
    const std::scoped_lock lock(m_mutex);
    m_session = std::move(session);
}

void DownloadManager::applyLimits()
{
    const Settings current = settings();
    m_limiter.setLimit(current.speedLimitBytes);
    uint64_t quotaBytes = 0;

    if (current.quotaEnabled) {
        constexpr uint64_t BYTES_PER_MEGABYTE = uint64_t{1024} * 1024;
        quotaBytes = current.quotaMegabytes * BYTES_PER_MEGABYTE;
    }

    m_limiter.setQuota(quotaBytes, std::chrono::hours(std::max(current.quotaHours, 1)));
}

// Downloads already running change their number of connections too, without restarting.
void DownloadManager::applyConnections()
{
    const Settings current = settings();

    for (const std::shared_ptr<Download>& download : all()) {
        download->setConnectionLimit(connectionsFor(current, download->request().url));
    }
}

std::shared_ptr<Download> DownloadManager::find(uint64_t id) const
{
    const std::scoped_lock lock(m_mutex);
    const auto found = std::ranges::find_if(m_items, [id](const Item& item) { return item.id == id; });

    if (found == m_items.end()) {
        return nullptr;
    }

    return found->download;
}

std::vector<std::shared_ptr<Download>> DownloadManager::all() const
{
    std::vector<std::shared_ptr<Download>> result;
    const std::scoped_lock lock(m_mutex);
    result.reserve(m_items.size());

    for (const Item& item : m_items) {
        result.push_back(item.download);
    }

    return result;
}

void DownloadManager::onProgress(uint64_t id, const DownloadProgress& progress)
{
    if (m_shuttingDown) {
        return;
    }

    bool statusChanged = false;
    {
        const std::scoped_lock lock(m_mutex);
        const auto found = std::ranges::find_if(m_items, [id](const Item& item) { return item.id == id; });

        if (found == m_items.end()) {
            return;
        }

        statusChanged = found->savedStatus != progress.status;
        found->savedStatus = progress.status;
    }

    if (m_listener) {
        m_listener(id, progress);
    }

    if (!statusChanged) {
        return;
    }

    saveList();

    if (isFinishedTurn(progress.status)) {
        schedule();
    }
}

// A thread that arrives while another one schedules only marks the request; the mutex owner
// runs the round again. This way nobody waits for anybody (start() may need to join a
// thread that is just reporting that it ended).
void DownloadManager::schedule()
{
    m_scheduleRequested = true;

    while (m_scheduleRequested) {
        const std::unique_lock lock(m_scheduleMutex, std::try_to_lock);

        if (!lock.owns_lock()) {
            return;
        }

        while (m_scheduleRequested.exchange(false)) {
            scheduleOnce();
        }
    }
}

// Queued downloads that fit in the free slots, in the order they came in.
std::vector<std::shared_ptr<Download>> DownloadManager::queuedToStart() const
{
    std::vector<std::shared_ptr<Download>> toStart;
    const std::scoped_lock lock(m_mutex);
    auto running = std::ranges::count_if(m_items, [](const Item& item) { return item.download->isRunning(); });

    for (const Item& item : m_items) {
        if (running >= m_settings.maxConcurrent) {
            break;
        }

        const bool waiting = !item.download->isRunning() && item.download->progress().status == DownloadStatus::Queued;

        if (waiting) {
            toStart.push_back(item.download);
            ++running;
        }
    }

    return toStart;
}

void DownloadManager::scheduleOnce()
{
    if (m_shuttingDown) {
        return;
    }

    for (const std::shared_ptr<Download>& download : queuedToStart()) {
        download->setTuning(tuningFor(download->request()));
        download->start();
    }

    for (const std::shared_ptr<Download>& download : all()) {
        download->reapFinishedThread();
    }
}

void DownloadManager::saveList() const
{
    KeyValueLines lines;
    {
        const std::scoped_lock lock(m_mutex);

        for (const Item& item : m_items) {
            appendItem(lines, item.id, item.download->request(), item.download->progress());
        }
    }

    static std::mutex fileMutex;
    const std::scoped_lock fileLock(fileMutex);
    writeKeyValueFile(listPath(), lines);
}

void DownloadManager::loadList()
{
    const std::optional<KeyValueLines> lines = readKeyValueFile(listPath());

    if (!lines) {
        return;
    }

    for (const SavedItem& saved : parseItems(*lines)) {
        if (saved.id == 0 || saved.request.url.empty()) {
            continue;
        }

        const std::shared_ptr<Download> download = createDownload(saved.id, saved.request);
        restoreItem(*download, saved);
        const std::scoped_lock lock(m_mutex);
        m_items.push_back(Item{.id = saved.id, .download = download, .savedStatus = download->progress().status});
        m_nextId = std::max(m_nextId, saved.id + 1);
    }
}

std::wstring DownloadManager::listPath() const
{
    return joinPath(m_dataDirectory, std::wstring(LIST_FILE));
}

std::wstring DownloadManager::settingsPath() const
{
    return joinPath(m_dataDirectory, std::wstring(SETTINGS_FILE));
}

std::wstring categoryLabel(const std::wstring& category)
{
    if (category.empty() || category == GENERAL_CATEGORY) {
        return tr("category.general");
    }

    return category;
}

} // namespace dl
