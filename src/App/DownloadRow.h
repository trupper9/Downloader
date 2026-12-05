#ifndef DOWNLOADER_APP_DOWNLOAD_ROW_H
#define DOWNLOADER_APP_DOWNLOAD_ROW_H

#include "Download.h"

namespace Downloader {

// One row of the list: builds the elements from Ui/DownloadRow.xaml and updates them
// directly on every engine notice (no binding).
class DownloadRow {
public:
    DownloadRow(uint64_t id, const dl::DownloadRequest& request);

    uint64_t id() const;
    winrt::Microsoft::UI::Xaml::FrameworkElement element() const;
    void update(const dl::DownloadProgress& progress);

    const dl::DownloadProgress& progress() const;
    const std::wstring& url() const;
    const std::wstring& directory() const;
    const std::wstring& category() const;
    bool canPause() const;
    bool canResume() const;
    bool isCompleted() const;

private:
    uint64_t m_id = 0;
    std::wstring m_url;
    std::wstring m_directory;
    std::wstring m_category;
    dl::DownloadProgress m_progress;

    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_icon{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_name{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_status{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressBar m_bar{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_detail{nullptr};
};

// Download id kept in the Tag of the row element (to map the list selection).
std::optional<uint64_t> rowIdOf(const winrt::Windows::Foundation::IInspectable& element);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_DOWNLOAD_ROW_H
