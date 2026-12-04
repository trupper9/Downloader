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
    // Tira a pasta atual da busca de DLLs: uma DLL plantada nela (ex.: Downloads) não é carregada.
    // SetDefaultDllDirectories não serve aqui: o WinUI carrega componentes próprios por caminho
    // relativo e o app fecha ao abrir (o teste de abertura em tests/app_smoke_test.py confere).
    SetDllDirectoryW(L"");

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
