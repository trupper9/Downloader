#ifndef DOWNLOADER_APP_TRAY_ANIMATOR_H
#define DOWNLOADER_APP_TRAY_ANIMATOR_H

#include "TrayIcon.h"

#include <chrono>
#include <map>
#include <optional>

namespace Downloader {

// Short notice the icon shows for a few seconds before going back to normal.
enum class TrayFlash { Completed, Paused, Failed };

// Decides which frame the tray icon shows: idle, the "downloading" animation or a notice
// (finished, paused, failed). Uses the black or white version depending on the taskbar theme.
class TrayAnimator {
public:
    explicit TrayAnimator(TrayIcon& tray);
    ~TrayAnimator();
    TrayAnimator(const TrayAnimator&) = delete;
    TrayAnimator& operator=(const TrayAnimator&) = delete;

    void setDownloading(bool downloading);
    void flash(TrayFlash flash);
    void refreshTheme();

private:
    using Clock = std::chrono::steady_clock;

    void tick();
    void showFrame(int frame);
    HICON iconFor(int frame);
    void clearCache();

    TrayIcon& m_tray;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{nullptr};
    bool m_downloading = false;
    int m_animationStep = 0;
    std::optional<int> m_flashFrame;
    Clock::time_point m_flashUntil;
    int m_shownFrame = -1;
    bool m_lightTheme = false;
    int m_iconSize = 0;
    std::map<int, HICON> m_icons;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_TRAY_ANIMATOR_H
