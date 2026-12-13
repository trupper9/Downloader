#ifndef DOWNLOADER_APP_CAPTURE_WINDOW_H
#define DOWNLOADER_APP_CAPTURE_WINDOW_H

#include <atomic>
#include <functional>
#include <memory>

#include "DownloadManager.h"
#include "MediaFetch.h"
#include "WindowShell.h"

namespace Downloader {

// Small window shown when a download is captured: URL, category, where to save and size; start now or later.
// Created once and reused: open() fills in the data of a new request.
class CaptureWindow
{
public:
    using Submit = std::function<void(const dl::NewDownload& download)>;
    // Closed without starting (Cancel, X or Esc).
    using Cancelled = std::function<void()>;

    CaptureWindow(HICON icon, const dl::Settings& settings);

    void open(const dl::NewDownload& proposal, const dl::Settings& settings, Submit submit,
              const std::shared_ptr<PerfTrace>& trace = nullptr);
    // For the next opening only: called if it closes without starting the download.
    void onCancelled(Cancelled cancelled);
    void prewarm();
    void onClosed(std::function<void()> callback);

private:
    void bindElements();
    void fillCategories();
    winrt::fire_and_forget probeServer(uint64_t generation);
    void showRemoteInfo(const dl::ProbeResult& result);
    winrt::fire_and_forget probeMedia(uint64_t generation);
    void showMediaInfo(const dl::MediaDetails& details);
    void resetQualities();
    std::wstring selectedQuality() const;
    void applyFileName(const std::wstring& fileName);
    void applyCategory(const std::wstring& category);
    std::wstring selectedCategory() const;
    std::wstring currentFileName() const;
    void setPath(const std::wstring& path);
    void submit(bool startNow);
    void browse();
    void focusStart();
    void showInfo(const std::wstring& text);
    void close();

    WindowShell m_shell;
    dl::NewDownload m_proposal;
    dl::Settings m_settings;
    Submit m_submit;
    Cancelled m_cancelled;     // cleared when the download starts, so closing after it is not a cancel
    uint64_t m_generation = 0; // ignores server answers from an earlier opening
    bool m_pathEdited = false;
    bool m_categoryPicked = false;
    bool m_updating = false;
    bool m_focusStart = false; // on activation, focus goes back to "Start download"
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    // Stops the yt-dlp of an earlier opening (a page that takes long to read) when the window is reused.
    std::shared_ptr<std::atomic<bool>> m_inspectCancel = std::make_shared<std::atomic<bool>>(false);

    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_url{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_name{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_icon{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_category{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_quality{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_path{nullptr};
    std::wstring m_pathValue; // the full path (the field may show it cut in the middle)
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_info{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressRing m_busy{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button m_start{nullptr};
};

} // namespace Downloader

#endif // DOWNLOADER_APP_CAPTURE_WINDOW_H
