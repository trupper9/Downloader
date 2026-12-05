#ifndef DOWNLOADER_CORE_DOWNLOAD_H
#define DOWNLOADER_CORE_DOWNLOAD_H

#include "Http.h"
#include "PartFile.h"
#include "RateLimiter.h"
#include "Remote.h"
#include "SegmentMap.h"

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

namespace dl {

constexpr int DEFAULT_CONNECTIONS = 8;
constexpr int MAX_CONNECTIONS = 32;
constexpr uint64_t DEFAULT_MIN_SEGMENT_BYTES = 1024 * 1024;

enum class DownloadStatus { Queued, Connecting, Downloading, Paused, Completed, Failed };

std::wstring statusKey(DownloadStatus status);                       // "queued", "paused"... (persistência)
std::optional<DownloadStatus> statusFromKey(const std::wstring& key);
std::wstring statusLabel(DownloadStatus status);                     // texto para a interface
bool isActive(DownloadStatus status);                                // Connecting ou Downloading

struct DownloadRequest {
    std::wstring url;
    std::wstring directory;
    std::wstring fileName;  // vazio = usar o nome que o servidor sugerir
    std::vector<std::wstring> headers;
    std::wstring category;
    std::wstring partDirectory;  // onde ficam .dlpart/.dlstate; vazio = junto do arquivo final
    bool overwrite = false;      // ao concluir, substitui um arquivo de mesmo nome em vez de numerar
    int maxConnections = DEFAULT_CONNECTIONS;
    uint64_t minSegmentBytes = DEFAULT_MIN_SEGMENT_BYTES;
    uint64_t speedLimit = 0;  // bytes/s só deste download, além do limite geral; 0 = sem limite
};

constexpr int DEFAULT_RETRY_LIMIT = 10;
constexpr std::chrono::seconds DEFAULT_RETRY_DELAY{5};

// Ajustes que vêm das configurações e valem a partir do próximo start().
struct DownloadTuning {
    std::shared_ptr<const HttpSession> session;
    int maxConnections = DEFAULT_CONNECTIONS;
    int retryAttempts = DEFAULT_RETRY_LIMIT;  // 0 = tentar para sempre
    std::chrono::seconds retryDelay = DEFAULT_RETRY_DELAY;
    std::optional<Credentials> login;
    bool useServerTime = false;
};

struct DownloadProgress {
    DownloadStatus status = DownloadStatus::Queued;
    std::wstring fileName;
    std::wstring filePath;
    std::optional<uint64_t> totalBytes;
    uint64_t receivedBytes = 0;
    double bytesPerSecond = 0.0;
    int connections = 0;
    bool resumable = false;
    std::wstring error;
    std::vector<Segment> segments;  // só os que faltam terminar
};

// Um download segmentado. start()/pause() podem ser chamados de qualquer thread; o trabalho
// roda numa thread de controle própria, com até `maxConnections` threads de conexão.
class Download {
public:
    using Listener = std::function<void(const DownloadProgress&)>;

    Download(RateLimiter& limiter, DownloadRequest request, Listener listener);
    ~Download();
    Download(const Download&) = delete;
    Download& operator=(const Download&) = delete;

    void setTuning(const DownloadTuning& tuning);  // chame antes de start()
    void start();
    void pause();
    void stop();  // pausa e espera as threads terminarem
    // Espera a thread de um download que já terminou, devolvendo o handle dela ao sistema. Sem
    // isso cada download concluído deixava um handle de thread aberto até sair da lista.
    void reapFinishedThread();
    void markQueued();
    void restoreIdleStatus(DownloadStatus status, const std::wstring& error);  // Paused ou Failed salvos
    void markCompleted(const std::wstring& filePath, uint64_t size);  // restaura o histórico
    void discardPartialFiles();                                       // só com o download parado
    void restoreSavedProgress();
    void setSpeedLimit(uint64_t bytesPerSecond);  // vale na hora, até no meio do download  // lê o .dlstate para mostrar o progresso antes de retomar

    bool isRunning() const;
    DownloadProgress progress() const;
    DownloadRequest request() const;

private:
    enum class FetchOutcome { Done, Retry, Throttled, Stopped, Fatal };

    // Registra a requisição para que pause() consiga cancelá-la de outra thread.
    class RequestTracker {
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
    void runWorkers(int count);
    void workerLoop(int worker);
    FetchOutcome fetchSegment(size_t index);
    RequestSpec segmentRequest(uint64_t position, uint64_t end) const;
    std::optional<FetchOutcome> rejectResponse(const HttpRequest& http, uint64_t position);
    FetchOutcome streamBody(HttpRequest& http, size_t index);
    FetchOutcome finishStream(size_t index);
    FetchOutcome transportFailure(const std::wstring& error);
    void monitor();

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
    RateLimiter m_ownLimiter;  // limite só deste download
    const Listener m_listener;

    mutable std::mutex m_mutex;  // protege os campos até m_speed
    DownloadRequest m_request;
    DownloadTuning m_tuning;
    DownloadStatus m_status = DownloadStatus::Queued;
    std::wstring m_error;
    std::wstring m_completedPath;
    RemoteFile m_remote;
    std::optional<uint64_t> m_totalSize;
    bool m_rangeable = false;
    double m_speed = 0.0;

    std::shared_ptr<const HttpSession> m_runSession;  // fixa durante uma execução

    SegmentMap m_segments;
    PartFile m_file;

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stopFlag{false};
    std::atomic<bool> m_pauseRequested{false};
    std::atomic<bool> m_aborted{false};
    std::atomic<int> m_activeWorkers{0};

    mutable std::mutex m_requestsMutex;
    std::set<HttpRequest*> m_requests;

    std::mutex m_wakeMutex;
    std::condition_variable m_wake;
    std::mutex m_threadMutex;  // protege m_thread: iniciar, esperar e recolher
    std::thread m_thread;
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_DOWNLOAD_H
