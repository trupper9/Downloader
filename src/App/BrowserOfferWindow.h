#ifndef DOWNLOADER_APP_BROWSER_OFFER_WINDOW_H
#define DOWNLOADER_APP_BROWSER_OFFER_WINDOW_H

#include <functional>
#include <memory>

#include "Settings.h"
#include "WindowShell.h"

namespace Downloader {

// Shown after the same browser download was cancelled twice: offers to leave that link to the browser
// for good (it goes to the browser list in the Options and opens in the browser now).
class BrowserOfferWindow
{
public:
    // true = download with the browser; false = Not now, X or Esc.
    using Decided = std::function<void(bool useBrowser)>;

    BrowserOfferWindow(HICON icon, const dl::Settings& settings);

    void open(const std::wstring& link, const dl::Settings& settings, Decided decided);

private:
    void decide(bool useBrowser);

    WindowShell m_shell;
    Decided m_decided;
};

} // namespace Downloader

#endif // DOWNLOADER_APP_BROWSER_OFFER_WINDOW_H
