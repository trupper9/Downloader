// The part of MainWindow that handles updates: look on GitHub (at start and every 6 hours), show
// the update window with the release notes, then download, install and restart on the new version.

#include "pch.h"

#include <chrono>
#include <format>
#include <thread>

#include "BrowserIntegration.h"
#include "Environment.h"
#include "Localization.h"
#include "MainWindow.h"
#include "WindowHelpers.h"

namespace Downloader {

namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr std::chrono::seconds FIRST_CHECK_DELAY{15};
constexpr std::chrono::seconds FAKE_FIRST_CHECK_DELAY{2};
constexpr std::chrono::hours CHECK_INTERVAL{6};
// Long enough for "Restarting..." to be seen before the app closes. The pause comes before the installer
// starts: once it runs, it does not wait for the app and swaps the install folder within seconds.
constexpr std::chrono::milliseconds RESTART_PAUSE{800};

// DOWNLOADER_FAKE_UPDATE=1 pretends a new version is out and simulates the download, so tests
// and screenshots can show the update windows without a published release.
constexpr std::wstring_view FAKE_UPDATE_VARIABLE = L"DOWNLOADER_FAKE_UPDATE";
constexpr std::wstring_view FAKE_VERSION = L"9.9.9";
constexpr std::wstring_view FAKE_NOTES = L"Faster windows and fewer surprises.\n\n"
                                         L"- New update window with the release notes.\n"
                                         L"- The update downloads and installs by itself.\n"
                                         L"- Downloads in progress continue after the restart.";
constexpr int FAKE_PERCENT_STEP = 4;
constexpr int FULL_PERCENT = 100;
constexpr std::chrono::milliseconds FAKE_STEP_TIME{80};

bool isFakeUpdate()
{
    static const bool value = dl::isEnvironmentSwitchOn(std::wstring(FAKE_UPDATE_VARIABLE));
    return value;
}

std::chrono::seconds firstCheckDelay()
{
    if (isFakeUpdate()) {
        return FAKE_FIRST_CHECK_DELAY;
    }

    return FIRST_CHECK_DELAY;
}

std::wstring firstLine(const std::wstring& text)
{
    const size_t start = text.find_first_not_of(L"#* \r\n");

    if (start == std::wstring::npos) {
        return {};
    }

    return text.substr(start, text.find_first_of(L"\r\n", start) - start);
}

bool isAlive(const std::weak_ptr<bool>& alive)
{
    const std::shared_ptr<bool> living = alive.lock();
    return living && *living;
}

bool simulateDownload(const std::function<void(int)>& progress)
{
    for (int percent = 0; percent <= FULL_PERCENT; percent += FAKE_PERCENT_STEP) {
        progress(percent);
        std::this_thread::sleep_for(FAKE_STEP_TIME);
    }

    return true;
}

} // namespace

void MainWindow::startUpdateChecks()
{
    m_updateBar = m_shell.element<controls::InfoBar>(L"UpdateBar");
    m_shell.element<controls::Button>(L"UpdateNowButton").Click([this](auto&&, auto&&) { openUpdateOffer(); });
    // The first check waits for the app to settle; after that the interval is hours.
    m_updateTimer = dispatcher().CreateTimer();
    m_updateTimer.Interval(firstCheckDelay());
    m_updateTimer.Tick([this](auto&&, auto&&) {
        // A running timer keeps its old interval for one more round: without the restart, the second check
        // came seconds after the first.
        m_updateTimer.Stop();
        m_updateTimer.Interval(CHECK_INTERVAL);
        m_updateTimer.Start();

        if (m_settings.checkUpdates) {
            checkForUpdates(false);
        }
    });

    m_updateTimer.Start();
}

winrt::fire_and_forget MainWindow::checkForUpdates(bool manual)
{
    if (m_updateBusy) {
        co_return;
    }

    m_updateBusy = true;
    const bool registerHost = !m_hostRegistered;
    m_hostRegistered = true;
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = dispatcher();

    co_await winrt::resume_background();
    const bool fake = isFakeUpdate();
    const bool installed = Updater::isInstalled() || fake;
    std::wstring version = appVersion();
    std::wstring error;
    std::optional<UpdateOffer> offer;

    if (fake) {
        offer = UpdateOffer{.version = std::wstring(FAKE_VERSION),
                            .notes = std::wstring(FAKE_NOTES),
                            .installFailed = Updater::failedToInstall(std::wstring(FAKE_VERSION))};
    }

    if (installed && !fake) {
        version = Updater::currentVersion();
        offer = m_updater.check(error);
    }

    // In the installed app, check the browser host registration (its path changes with each version).
    if (installed && !fake && registerHost) {
        registerBrowserHost();
    }

    co_await wil::resume_foreground(queue);

    if (!isAlive(alive)) {
        co_return;
    }

    m_updateBusy = false;
    m_installedVersion = version;

    if (!installed) {
        reportUpdateStatus(dl::tr("update.onlyInstalled"), false);
        co_return;
    }

    if (!error.empty()) {
        reportUpdateStatus(dl::trf("update.checkFailed", error), true);
        co_return;
    }

    if (!offer) {
        reportUpdateStatus(dl::tr("update.upToDate"), true);
        co_return;
    }

    showUpdateOffer(*offer, manual);
}

void MainWindow::showUpdateOffer(const UpdateOffer& offer, bool manual)
{
    m_offer = offer;
    std::wstring message = firstLine(offer.notes);

    if (message.empty()) {
        message = dl::tr("update.restartNote");
    }

    m_updateBar.Title(dl::trf("notify.updateTitle", offer.version));
    m_updateBar.Message(message);
    m_updateBar.Severity(controls::InfoBarSeverity::Informational);
    m_updateBar.IsOpen(true);
    m_shell.element<controls::Button>(L"UpdateNowButton").IsEnabled(true);
    reportUpdateStatus(dl::trf("update.versionAvailable", offer.version), true);

    // The update window opens by itself once per version; the bar stays as a reminder after "Later".
    const bool announced = m_announcedVersion == offer.version;
    m_announcedVersion = offer.version;

    if (announced && !manual) {
        return;
    }

    // The app already exited to install this version and the old one came back. Offering it again would
    // bring the same window back on every restart: say what happened and let the user try again.
    if (offer.installFailed && !manual) {
        showInstallFailure(offer.version);
        return;
    }

    openUpdateOffer();
}

void MainWindow::showInstallFailure(const std::wstring& version)
{
    openUpdateProgress(version);
    updateFailed(dl::tr("update.folderInUse"));
}

void MainWindow::openUpdateProgress(const std::wstring& version)
{
    if (!m_updateProgressWindow) {
        m_updateProgressWindow = std::make_unique<UpdateProgressWindow>(m_icon, m_settings);
    }

    m_updateProgressWindow->open(version, m_settings, [this] { installUpdate(); });
}

void MainWindow::openUpdateOffer()
{
    if (!m_offer || m_updateBusy) {
        return;
    }

    if (!m_updateOfferWindow) {
        m_updateOfferWindow = std::make_unique<UpdateOfferWindow>(m_icon, m_settings);
    }

    m_updateOfferWindow->open(*m_offer, m_installedVersion, m_settings, [this] { installUpdate(); });
}

winrt::fire_and_forget MainWindow::installUpdate()
{
    if (!m_offer || m_updateBusy) {
        co_return;
    }

    m_updateBusy = true;
    m_shell.element<controls::Button>(L"UpdateNowButton").IsEnabled(false);
    m_updateBar.Severity(controls::InfoBarSeverity::Informational);
    m_updateBar.Message(dl::tr("update.downloading"));

    openUpdateProgress(m_offer->version);
    // Reopens the way it is now: with the window, or only in the tray.
    const bool startInTray = !m_shell.isVisible();
    const bool fake = isFakeUpdate();
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = dispatcher();

    co_await winrt::resume_background();
    const std::function<void(int)> progress = [this, alive, queue](int percent) {
        postIfAlive(queue, alive, std::bind_front(&MainWindow::showUpdateProgress, this, percent));
    };

    std::wstring error;
    bool downloaded = fake && simulateDownload(progress);

    if (!fake) {
        downloaded = m_updater.download(progress, error);
    }

    co_await wil::resume_foreground(queue);

    if (!isAlive(alive)) {
        co_return;
    }

    if (!downloaded) {
        updateFailed(error);
        co_return;
    }

    m_updateBar.Message(dl::tr("update.restarting"));
    m_updateProgressWindow->showRestarting();

    co_await winrt::resume_after(RESTART_PAUSE);

    co_await wil::resume_foreground(queue);

    if (!isAlive(alive)) {
        co_return;
    }

    co_await winrt::resume_background();
    bool ready = fake;

    if (!fake) {
        ready = m_updater.applyOnExit(startInTray, error);
    }

    co_await wil::resume_foreground(queue);

    if (!isAlive(alive)) {
        co_return;
    }

    if (!ready) {
        updateFailed(error);
        co_return;
    }

    // A normal exit (downloads save their state), with no wait in between: the installer is already running,
    // swaps the version and starts the app again.
    exitApp();
}

void MainWindow::showUpdateProgress(int percent)
{
    m_updateBar.Message(dl::trf("update.downloadingPercent", percent));
    m_updateProgressWindow->showDownloading(percent);
}

void MainWindow::updateFailed(const std::wstring& error)
{
    m_updateBusy = false;
    m_shell.element<controls::Button>(L"UpdateNowButton").IsEnabled(true);
    m_updateBar.Severity(controls::InfoBarSeverity::Error);
    m_updateBar.Message(dl::trf("update.failed", error));
    m_updateProgressWindow->showFailed(error);
}

void MainWindow::reportUpdateStatus(const std::wstring& status, bool canCheck)
{
    m_updateStatus = status;

    if (!m_settingsWindow) {
        return;
    }

    m_settingsWindow->setUpdateStatus(m_installedVersion, status, canCheck);
}

} // namespace Downloader
