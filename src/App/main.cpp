#include "pch.h"

#include "App.h"
#include "ExternalRequest.h"
#include "Pipe.h"
#include "Updater.h"

#include <chrono>

namespace {

constexpr std::chrono::milliseconds HANDOFF_TIMEOUT{300};

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // Instalar, atualizar e desinstalar chamam o exe com argumentos próprios: trata e sai aqui.
    Downloader::runInstallerHooks();
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    // Se o app já está aberto, entrega o pedido (ou "mostrar a janela") a ele e sai.
    if (dl::sendToApp(Downloader::commandLineRequest(), HANDOFF_TIMEOUT)) {
        return 0;
    }
    winrt::Microsoft::UI::Xaml::Application::Start([](auto&&) { winrt::make<Downloader::App>(); });
    return 0;
}
