#ifndef DOWNLOADER_APP_PROGRESS_WINDOW_H
#define DOWNLOADER_APP_PROGRESS_WINDOW_H

#include "DownloadManager.h"
#include "WindowShell.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace Downloader {

// Janela de um download em andamento: estado, tamanho, velocidade, tempo restante, onde cada
// conexão está no arquivo, limite de velocidade só dele e o que fazer ao concluir.
// Uma por download; reaproveitada pelo WindowPool.
class ProgressWindow {
public:
    struct Actions {
        std::function<void(uint64_t id)> pause;
        std::function<void(uint64_t id)> resume;
        std::function<void(uint64_t id, uint64_t bytesPerSecond)> setSpeedLimit;
    };

    ProgressWindow(HICON icon, const dl::Settings& settings, Actions actions);

    void open(const dl::DownloadEntry& entry, const dl::Settings& settings);
    void update(const dl::DownloadProgress& progress);
    void focus();
    uint64_t downloadId() const;
    bool isOpen() const;

    void prewarm();
    void onClosed(std::function<void()> callback);

private:
    template <typename Element>
    Element element(std::wstring_view name) const;

    void bindControls();
    void showTab(std::wstring_view tag);
    void selectFirstTab();
    void setDetailsVisible(bool visible);
    void applySpeedLimit();
    void showTitle(const dl::DownloadProgress& progress);
    void showNumbers(const dl::DownloadProgress& progress);
    void showParts(const dl::DownloadProgress& progress);
    void showPauseButton(const dl::DownloadProgress& progress);
    void finishIfCompleted(const dl::DownloadProgress& progress);

    WindowShell m_shell;
    Actions m_actions;
    uint64_t m_id = 0;
    bool m_detailsVisible = true;
    bool m_loading = false;
    bool m_firstTabPending = false;  // ao ativar, volta para a aba Progresso
    dl::DownloadProgress m_progress;
    std::function<void()> m_onClosed;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_PROGRESS_WINDOW_H
