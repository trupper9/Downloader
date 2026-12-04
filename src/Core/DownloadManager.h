#ifndef DOWNLOADER_CORE_DOWNLOAD_MANAGER_H
#define DOWNLOADER_CORE_DOWNLOAD_MANAGER_H

#include "Download.h"
#include "Http.h"
#include "Paths.h"
#include "RateLimiter.h"
#include "Settings.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace dl {

// Nome interno da categoria padrão (gravado na lista); na tela aparece traduzido.
constexpr std::wstring_view GENERAL_CATEGORY = L"Geral";

// Nome de categoria para mostrar: a padrão sai no idioma do app, as outras como o usuário escreveu.
std::wstring categoryLabel(const std::wstring& category);

struct NewDownload {
    std::wstring url;
    std::wstring directory;  // vazio = pasta da categoria
    std::wstring fileName;   // vazio = nome sugerido pelo servidor
    std::wstring category;   // vazio = descobrir pela extensão
    std::vector<std::wstring> headers;
    bool fromBrowser = false;  // pedidos do navegador já trazem o User-Agent dele
    bool overwrite = false;    // substituir o arquivo existente ao concluir
    bool startNow = true;
};

struct DownloadEntry {
    uint64_t id = 0;
    DownloadRequest request;
    DownloadProgress progress;
};

// Fila de downloads: no máximo `maxConcurrent` rodando, o resto espera na ordem em que entrou.
// A lista e as configurações ficam gravadas em `dataDirectory` e voltam ao abrir o app.
class DownloadManager {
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
    void setSpeedLimit(uint64_t id, uint64_t bytesPerSecond);  // 0 = sem limite próprio
    void remove(uint64_t id, bool deleteFiles);
    void pauseAll();
    void resumeAll();

    std::vector<DownloadEntry> entries() const;
    std::optional<DownloadEntry> entry(uint64_t id) const;
    std::optional<uint64_t> findByUrl(const std::wstring& url) const;

    Settings settings() const;
    void applySettings(const Settings& settings);
    std::optional<RateLimiter::Clock::time_point> quotaBlockedUntil() const;

    // Categoria que um arquivo novo receberia ("Geral" se nenhuma casar com a extensão).
    std::wstring categoryOf(const std::wstring& fileName) const;

private:
    struct Item {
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
    void onProgress(uint64_t id, const DownloadProgress& progress);
    void schedule();
    void scheduleOnce();
    void saveList() const;
    void loadList();
    std::wstring listPath() const;
    std::wstring settingsPath() const;

    const std::wstring m_dataDirectory;
    const Listener m_listener;
    RateLimiter m_limiter;

    mutable std::mutex m_mutex;  // protege m_items, m_settings, m_session e m_nextId
    std::vector<Item> m_items;
    Settings m_settings;
    std::shared_ptr<const HttpSession> m_session;
    uint64_t m_nextId = 1;

    std::mutex m_scheduleMutex;
    std::atomic<bool> m_scheduleRequested{false};
    std::atomic<bool> m_shuttingDown{false};
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_DOWNLOAD_MANAGER_H
