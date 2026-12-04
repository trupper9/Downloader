#ifndef DOWNLOADER_APP_CAPTURE_WINDOW_H
#define DOWNLOADER_APP_CAPTURE_WINDOW_H

#include "DownloadManager.h"
#include "GlassBackdrop.h"

#include <functional>
#include <memory>

namespace Downloader {

// Janelinha que aparece quando um download é capturado: URL, categoria, onde salvar e tamanho; iniciar agora ou depois.
class CaptureWindow {
public:
    struct Callbacks {
        std::function<void(const dl::NewDownload& download)> submit;
        std::function<void(CaptureWindow* window)> closed;
    };

    CaptureWindow(dl::NewDownload proposal, const dl::Settings& settings, HICON icon, Callbacks callbacks);
    ~CaptureWindow();
    CaptureWindow(const CaptureWindow&) = delete;
    CaptureWindow& operator=(const CaptureWindow&) = delete;

    void show();
    void close();

private:
    void bindElements();
    void configureWindow(HICON icon);
    void fillCategories();
    winrt::fire_and_forget probeServer();
    void showRemoteInfo(const dl::ProbeResult& result);
    void applyFileName(const std::wstring& fileName);
    void applyCategory(const std::wstring& category);
    std::wstring selectedCategory() const;
    std::wstring currentFileName() const;
    void setPath(const std::wstring& path);
    void submit(bool startNow);
    void browse();

    dl::NewDownload m_proposal;
    dl::Settings m_settings;
    Callbacks m_callbacks;
    bool m_pathEdited = false;
    bool m_categoryPicked = false;
    bool m_updating = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    std::unique_ptr<GlassBackdrop> m_glass;
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_url{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_category{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_path{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_info{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressRing m_busy{nullptr};
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_CAPTURE_WINDOW_H
