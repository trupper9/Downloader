#ifndef DOWNLOADER_APP_COMPLETED_WINDOW_H
#define DOWNLOADER_APP_COMPLETED_WINDOW_H

#include "Download.h"
#include "GlassBackdrop.h"

#include <functional>
#include <memory>

namespace Downloader {

// Aviso de "download concluído" com Abrir / Abrir pasta / Fechar.
class CompletedWindow {
public:
    using Closed = std::function<void(CompletedWindow* window, bool dontShowAgain)>;

    CompletedWindow(const dl::DownloadProgress& progress, const dl::Settings& settings, HICON icon, Closed closed);
    ~CompletedWindow();
    CompletedWindow(const CompletedWindow&) = delete;
    CompletedWindow& operator=(const CompletedWindow&) = delete;

    void show();

private:
    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    std::unique_ptr<GlassBackdrop> m_glass;
    std::wstring m_filePath;
    Closed m_closed;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_COMPLETED_WINDOW_H
