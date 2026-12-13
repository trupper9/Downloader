#ifndef DOWNLOADER_CORE_DOWNLOAD_MANAGER_H
#define DOWNLOADER_CORE_DOWNLOAD_MANAGER_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "Download.h"
#include "Http.h"
#include "Paths.h"
#include "RateLimiter.h"
#include "Settings.h"

namespace dl {

// Internal name of the default category (saved in the list); the screen shows it translated.
constexpr std::wstring_view GENERAL_CATEGORY = L"Geral";

// Category name to show: the default one in the app language, the others as the user wrote them.
std::wstring categoryLabel(const std::wstring& category);

struct NewDownload
{
    std::wstring url;
    std::wstring link;      // the link clicked in the browser, before redirects (empty = url)
    std::wstring directory; // empty = the category folder
    std::wstring fileName;  // empty = the name the server suggests
    std::wstring category;  // empty = find out from the extension
    std::vector<std::wstring> headers;
    MediaKind media = MediaKind::File;
    std::wstring quality; // videos: see DownloadRequest
    std::wstring audio;
    bool fromBrowser = false; // browser requests already bring its User-Agent
    bool overwrite = false;   // replace the existing file when done
    bool startNow = true;
};

struct DownloadEntry
{
    uint64_t id = 0;
    DownloadRequest request;
    DownloadProgress progress;
};

// Download queue: at most `maxConcurrent` running, the rest waits in the order it came in.
// The list and the settings are saved in `dataDirectory` and come back when the app opens.
class DownloadManager
{
public:
    using Listener = std::function<void(uint64_t id, const DownloadProgress& progress)>;

    DownloadManager(std::wstring dataDirectory, Listener listener);
    ~DownloadManager();
    DownloadManager(const DownloadManager&) = delete;
    DownloadManager& operator=(const DownloadManager&) = delete;

    void load();
    uint64_t add(const NewDownload& download);
    void pause(uint64_t id);
    void resume(uint64_t id);
    void setSpeedLimit(uint64_t id, uint64_t bytesPerSecond); // 0 = no limit of its own
    void remove(uint64_t id, bool deleteFiles);
    void pauseAll();
    void resumeAll();

    std::vector<DownloadEntry> entries() const;
    std::optional<DownloadEntry> entry(uint64_t id) const;
    std::optional<uint64_t> findByUrl(const std::wstring& url) const;

    Settings settings() const;
    void applySettings(const Settings& settings);
    std::optional<RateLimiter::Clock::time_point> quotaBlockedUntil() const;

    // Category a new file would get ("General" if none matches the extension).
    std::wstring categoryOf(const std::wstring& fileName) const;

private:
    struct Item
    {
        uint64_t id = 0;
        std::shared_ptr<Download> download;
        DownloadStatus savedStatus = DownloadStatus::Queued;
    };

    std::shared_ptr<Download> createDownload(uint64_t id, const DownloadRequest& request);
    std::shared_ptr<Download> find(uint64_t id) const;
    std::vector<std::shared_ptr<Download>> all() const;
    DownloadTuning tuningFor(const DownloadRequest& request) const;
    void rebuildSession();
    void applyLimits();
    void applyConnections();
    void onProgress(uint64_t id, const DownloadProgress& progress);
    void schedule();
    std::vector<std::shared_ptr<Download>> queuedToStart() const;
    void shutDown();
    void scheduleOnce();
    void saveList() const;
    void loadList();
    std::wstring listPath() const;
    std::wstring settingsPath() const;

    const std::wstring m_dataDirectory;
    const Listener m_listener;
    RateLimiter m_limiter;

    mutable std::mutex m_mutex; // guards m_items, m_settings, m_session and m_nextId
    std::vector<Item> m_items;
    Settings m_settings;
    std::shared_ptr<const HttpSession> m_session;
    uint64_t m_nextId = 1;

    std::mutex m_scheduleMutex;
    std::atomic<bool> m_scheduleRequested{false};
    std::atomic<bool> m_shuttingDown{false};
};

} // namespace dl

#endif // DOWNLOADER_CORE_DOWNLOAD_MANAGER_H
