#ifndef DOWNLOADER_APP_UPDATE_OFFER_WINDOW_H
#define DOWNLOADER_APP_UPDATE_OFFER_WINDOW_H

#include "Updater.h"
#include "WindowShell.h"

#include <functional>
#include <string>

namespace Downloader {

// "A new version is out": shows the release notes and asks whether to update now or later.
class UpdateOfferWindow {
public:
    UpdateOfferWindow(HICON icon, const dl::Settings& settings);

    void open(const UpdateOffer& offer, const std::wstring& currentVersion, const dl::Settings& settings,
              std::function<void()> accepted);
    bool isVisible() const;

private:
    void showNotes(const std::wstring& markdown);

    WindowShell m_shell;
    std::function<void()> m_accepted;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_UPDATE_OFFER_WINDOW_H
