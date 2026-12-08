#include "pch.h"

#include <chrono>

#include "App.h"
#include "BrowserIntegration.h"
#include "ExternalRequest.h"
#include "Localization.h"
#include "Paths.h"
#include "Pipe.h"
#include "Settings.h"
#include "Updater.h"

namespace {

constexpr std::chrono::milliseconds HANDOFF_TIMEOUT{300};

} // namespace

int WINAPI wWinMain([[maybe_unused]] HINSTANCE hInstance, [[maybe_unused]] HINSTANCE hPrevInstance,
                    [[maybe_unused]] PWSTR lpCmdLine, [[maybe_unused]] int nShowCmd)
{
    // Removes the current folder from the DLL search: a DLL planted there (e.g. Downloads) is not loaded.
    // SetDefaultDllDirectories does not work here: WinUI loads its own components by relative
    // path and the app closes on start (the start test in tests/app_smoke_test.py checks it).
    SetDllDirectoryW(L"");

    // Install, update and uninstall call the exe with their own arguments: handle them and exit here.
    Downloader::runInstallerHooks();

    // Started from the install folder, the app (and every program it opens) would keep that folder in use
    // and the next update could not swap it.
    dl::leaveStartFolder();

    if (Downloader::hasArgument(Downloader::REGISTER_BROWSER_ARGUMENT)) {
        Downloader::registerBrowserHost();
        return 0;
    }

    if (Downloader::hasArgument(Downloader::UNREGISTER_BROWSER_ARGUMENT)) {
        Downloader::unregisterBrowserHost();
        return 0;
    }

    // The language comes before any screen: the texts go into the XAML when it is built.
    dl::useLanguage(dl::loadSettings(dl::settingsFilePath()).language);
    winrt::init_apartment(winrt::apartment_type::single_threaded);

    // If the app is already open, hand it the request (or "show the window") and exit.
    if (dl::sendToApp(Downloader::commandLineRequest(), HANDOFF_TIMEOUT)) {
        return 0;
    }

    winrt::Microsoft::UI::Xaml::Application::Start([](auto&&) { winrt::make<Downloader::App>(); });

    return 0;
}
