#include "pch.h"

#include "Updater.h"

#include "BrowserIntegration.h"
#include "ExternalRequest.h"
#include "Localization.h"
#include "Shell.h"
#include "Text.h"

#pragma warning(push, 0)
#include "Velopack.hpp"
#pragma warning(pop)

#include <cstdlib>
#include <stdexcept>
#include <vector>

namespace Downloader {

namespace {

constexpr char REPOSITORY_URL[] = "https://github.com/trupper9/Downloader";
// Para testar updates sem GitHub: aponta para uma pasta (ou URL) com as releases do vpk.
constexpr wchar_t SOURCE_OVERRIDE_VARIABLE[] = L"DOWNLOADER_UPDATE_SOURCE";
constexpr int MAX_PERCENT = 100;

std::wstring sourceOverride()
{
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(SOURCE_OVERRIDE_VARIABLE, buffer, MAX_PATH);

    if (length == 0 || length >= MAX_PATH) {
        return {};
    }

    return std::wstring(buffer, length);
}

// Lança exceção (do Velopack) se o app não foi instalado pelo Setup.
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

// Hooks do instalador: sem interface e com tempo curto (15 a 30 s), então só registro.
void onInstalled(void*, const char*)
{
    registerBrowserHost();
}

void onUninstalling(void*, const char*)
{
    unregisterBrowserHost();
    setStartWithWindows(false);
}

}  // namespace

struct Updater::State {
    std::optional<Velopack::UpdateInfo> pending;
};

Updater::Updater()
    : m_state(std::make_unique<State>())
{
}

Updater::~Updater() = default;

bool Updater::isInstalled() const
{
    try {
        createManager();
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::wstring Updater::currentVersion() const
{
    try {
        return dl::fromUtf8(createManager()->GetCurrentVersion());
    } catch (const std::exception&) {
        return appVersion();
    }
}

std::optional<UpdateOffer> Updater::check(std::wstring& error)
{
    const std::lock_guard lock(m_mutex);

    try {
        const auto manager = createManager();
        m_state->pending = manager->CheckForUpdates();

        if (!m_state->pending) {
            return std::nullopt;
        }

        const Velopack::VelopackAsset& release = m_state->pending->TargetFullRelease;

        return UpdateOffer{dl::fromUtf8(release.Version), dl::fromUtf8(release.NotesMarkdown)};
    } catch (const std::exception& exception) {
        error = describe(exception);
        return std::nullopt;
    }
}

bool Updater::download(const std::function<void(int)>& progress, std::wstring& error)
{
    const std::lock_guard lock(m_mutex);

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
    const std::lock_guard lock(m_mutex);

    if (!m_state->pending) {
        error = dl::tr("update.noneDownloaded");
        return false;
    }

    std::vector<std::string> restartArguments;

    if (startInTray) {
        restartArguments.push_back(dl::toUtf8(TRAY_ARGUMENT));
    }

    try {
        const auto manager = createManager();
        manager->WaitExitThenApplyUpdates(*m_state->pending, true, true, restartArguments);

        return true;
    } catch (const std::exception& exception) {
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

}  // namespace Downloader
