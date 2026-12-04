#include "pch.h"

#include "App.h"
#include "BrowserIntegration.h"
#include "ExternalRequest.h"
#include "Localization.h"
#include "Paths.h"
#include "Pipe.h"
#include "Settings.h"
#include "Updater.h"

#include <chrono>

namespace {

constexpr std::chrono::milliseconds HANDOFF_TIMEOUT{300};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // DLLs só da pasta do app e do System32: uma DLL plantada na pasta atual (ex.: Downloads)
    // não é carregada no lugar de uma do sistema.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);

    // Instalar, atualizar e desinstalar chamam o exe com argumentos próprios: trata e sai aqui.
    Downloader::runInstallerHooks();

    if (Downloader::hasArgument(Downloader::REGISTER_BROWSER_ARGUMENT)) {
        Downloader::registerBrowserHost();

        return 0;
    }

    if (Downloader::hasArgument(Downloader::UNREGISTER_BROWSER_ARGUMENT)) {
        Downloader::unregisterBrowserHost();

        return 0;
    }

    // O idioma vem antes de qualquer tela: os textos entram no XAML na hora de montar.
    dl::useLanguage(dl::loadSettings(dl::settingsFilePath()).language);
    winrt::init_apartment(winrt::apartment_type::single_threaded);

    // Se o app já está aberto, entrega o pedido (ou "mostrar a janela") a ele e sai.
    if (dl::sendToApp(Downloader::commandLineRequest(), HANDOFF_TIMEOUT)) {
        return 0;
    }

    winrt::Microsoft::UI::Xaml::Application::Start([](auto&&) { winrt::make<Downloader::App>(); });

    return 0;
}
