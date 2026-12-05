#ifndef DOWNLOADER_APP_UPDATE_PROGRESS_WINDOW_H
#define DOWNLOADER_APP_UPDATE_PROGRESS_WINDOW_H

#include "WindowShell.h"

#include <functional>
#include <string>

namespace Downloader {

// Shows the update being done: download progress, then preparing, then restarting. On failure it
// shows the error and offers to try again.
class UpdateProgressWindow {
public:
    UpdateProgressWindow(HICON icon, const dl::Settings& settings);

    void open(const std::wstring& version, const dl::Settings& settings, std::function<void()> retry);
    void showDownloading(int percent);
    void showPreparing();
    void showRestarting();
    void showFailed(const std::wstring& error);

private:
    void showStatus(const std::wstring& status);
    void showWorking(bool isWorking);

    WindowShell m_shell;
    std::function<void()> m_retry;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_UPDATE_PROGRESS_WINDOW_H
