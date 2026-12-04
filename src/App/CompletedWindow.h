#ifndef DOWNLOADER_APP_COMPLETED_WINDOW_H
#define DOWNLOADER_APP_COMPLETED_WINDOW_H

#include "Download.h"
#include "WindowShell.h"

#include <functional>
#include <memory>

namespace Downloader {

// Aviso de "download concluído" com Abrir / Abrir pasta / Fechar. Reaproveitada.
class CompletedWindow {
public:
    using Closed = std::function<void(bool dontShowAgain)>;

    CompletedWindow(HICON icon, const dl::Settings& settings);

    void open(const dl::DownloadProgress& progress, const dl::Settings& settings, Closed closed,
              const std::shared_ptr<PerfTrace>& trace = nullptr);
    void prewarm();
    void onClosed(std::function<void()> callback);

private:
    WindowShell m_shell;
    std::wstring m_filePath;
    Closed m_closed;
    std::function<void()> m_onClosed;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_COMPLETED_WINDOW_H
