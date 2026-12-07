#ifndef DOWNLOADER_APP_PROGRESS_WINDOW_H
#define DOWNLOADER_APP_PROGRESS_WINDOW_H

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "DownloadManager.h"
#include "WindowShell.h"

namespace Downloader {

// Window for a running download: status, size, speed, time left, where each
// connection is in the file, its own speed limit and what to do when done.
// One per download; reused by WindowPool.
class ProgressWindow
{
public:
    struct Actions
    {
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
    void focusPauseButton();
    void setDetailsVisible(bool visible);
    void applySpeedLimit();
    void showTitle(const dl::DownloadProgress& progress);
    void showNumbers(const dl::DownloadProgress& progress);
    void showParts(const dl::DownloadProgress& progress);
    void showDoneStretches(const dl::DownloadProgress& progress);
    void showPartRows(const dl::DownloadProgress& progress);
    void clearParts();
    void showPauseButton(const dl::DownloadProgress& progress);
    void finishIfCompleted(const dl::DownloadProgress& progress);

    WindowShell m_shell;
    Actions m_actions;
    uint64_t m_id = 0;
    bool m_detailsVisible = true;
    bool m_loading = false;
    bool m_focusPending = false; // on activation, focus goes back to Pause
    dl::DownloadProgress m_progress;
    // Rectangles of the main bar, by the part that follows each stretch (see doneStretches).
    std::map<uint64_t, winrt::Microsoft::UI::Xaml::Shapes::Rectangle> m_doneBars;
    std::vector<uint64_t> m_partStarts; // start of the part shown in each connection row
    std::function<void()> m_onClosed;
};

} // namespace Downloader

#endif // DOWNLOADER_APP_PROGRESS_WINDOW_H
