#include "pch.h"

#include "Updater.h"

#include "BrowserIntegration.h"
#include "Environment.h"
#include "ExternalRequest.h"
#include "Localization.h"
#include "Paths.h"
#include "Shell.h"
#include "Text.h"
#include "UpdateAttempt.h"

#pragma warning(push, 0)
#include "Velopack.hpp"
#pragma warning(pop)

#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace Downloader {

namespace {

constexpr const char* REPOSITORY_URL = "https://github.com/trupper9/Downloader";
// To test updates without GitHub: points to a folder (or URL) with the vpk releases.
constexpr std::wstring_view SOURCE_OVERRIDE_VARIABLE = L"DOWNLOADER_UPDATE_SOURCE";
constexpr int MAX_PERCENT = 100;

std::wstring sourceOverride()
{
    return dl::environmentValue(std::wstring(SOURCE_OVERRIDE_VARIABLE));
}

// Throws an exception (from Velopack) if the app was not installed by Setup.
std::unique_ptr<Velopack::UpdateManager> createManager()
{
    const std::wstring local = sourceOverride();

    if (!local.empty()) {
        return std::make_unique<Velopack::UpdateManager>(dl::toUtf8(local));
    }

    auto source = std::make_unique<Velopack::GithubSource>(REPOSITORY_URL, "", false);

    return std::make_unique<Velopack::UpdateManager>(std::move(source));
}

std::wstring describe(const std::exception& error)
{
    return dl::fromUtf8(error.what());
}

void reportProgress(void* userData, size_t percent)
{
    const auto* progress = static_cast<const std::function<void(int)>*>(userData);
    (*progress)(static_cast<int>(std::min<size_t>(percent, MAX_PERCENT)));
}

// Installer hooks: no interface and little time (15 to 30 s), so only logging.
void onInstalled([[maybe_unused]] void* context, [[maybe_unused]] const char* version)
{
    registerBrowserHost();
}

void onUninstalling([[maybe_unused]] void* context, [[maybe_unused]] const char* version)
{
    unregisterBrowserHost();
    setStartWithWindows(false);
}

} // namespace

struct Updater::State
{
    std::optional<Velopack::UpdateInfo> pending;
};

Updater::Updater() : m_state(std::make_unique<State>())
{}

Updater::~Updater() = default;

bool Updater::isInstalled()
{
    try {
        createManager();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::wstring Updater::currentVersion()
{
    try {
        return dl::fromUtf8(createManager()->GetCurrentVersion());
    } catch (const std::exception&) {
        return appVersion();
    }
}

bool Updater::failedToInstall(const std::wstring& version)
{
    const std::wstring path = dl::updateAttemptPath();

    if (dl::isRepeatedUpdateOffer(dl::lastUpdateAttempt(path), version)) {
        return true;
    }

    dl::forgetUpdateAttempt(path);

    return false;
}

std::optional<UpdateOffer> Updater::check(std::wstring& error)
{
    const std::scoped_lock lock(m_mutex);

    try {
        const auto manager = createManager();
        m_state->pending = manager->CheckForUpdates();

        if (!m_state->pending) {
            dl::forgetUpdateAttempt(dl::updateAttemptPath());
            return std::nullopt;
        }

        const Velopack::VelopackAsset& release = m_state->pending->TargetFullRelease;
        const std::wstring version = dl::fromUtf8(release.Version);

        return UpdateOffer{.version = version,
                           .notes = dl::fromUtf8(release.NotesMarkdown),
                           .installFailed = failedToInstall(version)};
    } catch (const std::exception& exception) {
        error = describe(exception);
        return std::nullopt;
    }
}

bool Updater::download(const std::function<void(int)>& progress, std::wstring& error)
{
    const std::scoped_lock lock(m_mutex);

    if (!m_state->pending) {
        error = dl::tr("update.nonePending");
        return false;
    }

    try {
        const auto manager = createManager();
        std::function<void(int)> callback = progress;
        manager->DownloadUpdates(*m_state->pending, reportProgress, &callback);

        return true;
    } catch (const std::exception& exception) {
        error = describe(exception);
        return false;
    }
}

bool Updater::applyOnExit(bool startInTray, std::wstring& error)
{
    const std::scoped_lock lock(m_mutex);

    if (!m_state->pending) {
        error = dl::tr("update.noneDownloaded");
        return false;
    }

    std::vector<std::string> restartArguments;

    if (startInTray) {
        restartArguments.push_back(dl::toUtf8(TRAY_ARGUMENT));
    }

    // Noted before the installer starts: if the old version comes back, it knows the swap failed.
    const std::wstring attemptPath = dl::updateAttemptPath();
    dl::rememberUpdateAttempt(attemptPath, dl::fromUtf8(m_state->pending->TargetFullRelease.Version));

    try {
        const auto manager = createManager();
        manager->WaitExitThenApplyUpdates(*m_state->pending, true, true, restartArguments);

        return true;
    } catch (const std::exception& exception) {
        dl::forgetUpdateAttempt(attemptPath);
        error = describe(exception);

        return false;
    }
}

std::wstring appVersion()
{
    return dl::fromUtf8(DOWNLOADER_VERSION);
}

void runInstallerHooks()
{
    Velopack::VelopackApp::Build()
        .OnAfterInstall(onInstalled)
        .OnAfterUpdate(onInstalled)
        .OnBeforeUninstall(onUninstalling)
        .Run();
}

} // namespace Downloader
