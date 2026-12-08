#ifndef DOWNLOADER_APP_UPDATER_H
#define DOWNLOADER_APP_UPDATER_H

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace Downloader {

struct UpdateOffer
{
    std::wstring version;
    std::wstring notes; // release notes in markdown
    // An earlier run downloaded this version and exited to install it, and the old version came back.
    bool installFailed = false;
};

// Installer and updates through Velopack (GitHub releases). Only works in the app installed by
// Setup; in the development build isInstalled() is false and nothing is tried.
// check/download/apply block (network and disk): call them off the window thread.
class Updater
{
public:
    Updater();
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    static bool isInstalled();
    static std::wstring currentVersion();
    // Tells if an earlier run already exited to install this version (and the old one came back). The
    // note of any other attempt is dropped: that update happened, or a newer one replaced it.
    static bool failedToInstall(const std::wstring& version);

    std::optional<UpdateOffer> check(std::wstring& error);
    bool download(const std::function<void(int percent)>& progress, std::wstring& error);
    // Starts the installer, which swaps the version and starts the app again. It does not wait for the
    // app: the caller must exit right after this, with nothing else left to do.
    bool applyOnExit(bool startInTray, std::wstring& error);

private:
    struct State;
    std::unique_ptr<State> m_state;
    mutable std::mutex m_mutex;
};

// Version of this build ("0.0.0-dev" outside the package).
std::wstring appVersion();

// First thing in wWinMain: handles the installer hooks (--veloapp-install, -updated,
// -uninstall). In those cases the process does the job and ends right here.
void runInstallerHooks();

} // namespace Downloader

#endif // DOWNLOADER_APP_UPDATER_H
