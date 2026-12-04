// Parte da MainWindow que cuida das atualizações: procurar no GitHub (ao abrir e a cada 6 h),
// avisar (InfoBar e balão da bandeja), baixar e reiniciar na versão nova.

#include "pch.h"

#include "MainWindow.h"

#include "BrowserIntegration.h"

#include <chrono>
#include <format>

namespace Downloader {

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr std::chrono::seconds FIRST_CHECK_DELAY{15};
constexpr std::chrono::hours CHECK_INTERVAL{6};

std::wstring firstLine(const std::wstring& text)
{
    const size_t start = text.find_first_not_of(L"#* \r\n");
    if (start == std::wstring::npos) {
        return {};
    }
    return text.substr(start, text.find_first_of(L"\r\n", start) - start);
}

}  // namespace

void MainWindow::startUpdateChecks()
{
    m_updateBar = m_shell.element<Controls::InfoBar>(L"UpdateBar");
    m_shell.element<Controls::Button>(L"UpdateNowButton").Click([this](auto&&, auto&&) { installUpdate(); });
    // A primeira busca espera o app assentar; depois o intervalo passa a ser de horas.
    m_updateTimer = dispatcher().CreateTimer();
    m_updateTimer.Interval(FIRST_CHECK_DELAY);
    m_updateTimer.Tick([this](auto&&, auto&&) {
        m_updateTimer.Interval(CHECK_INTERVAL);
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
    const bool installed = m_updater.isInstalled();
    std::wstring version = appVersion();
    std::wstring error;
    std::optional<UpdateOffer> offer;
    if (installed) {
        version = m_updater.currentVersion();
        offer = m_updater.check(error);
    }
    // No app instalado, confere o registro do host do navegador (o caminho muda a cada versão).
    if (installed && registerHost) {
        registerBrowserHost();
    }
    co_await wil::resume_foreground(queue);

    const std::shared_ptr<bool> living = alive.lock();
    if (!living || !*living) {
        co_return;
    }
    m_updateBusy = false;
    m_installedVersion = version;
    if (!installed) {
        reportUpdateStatus(L"Atualizações só funcionam na versão instalada pelo Setup.", false);
        co_return;
    }
    if (!error.empty()) {
        reportUpdateStatus(L"Não foi possível procurar: " + error, true);
        co_return;
    }
    if (!offer) {
        reportUpdateStatus(L"Você está na versão mais recente.", true);
        co_return;
    }
    showUpdateOffer(*offer);
    if (manual) {
        show();
    }
}

void MainWindow::showUpdateOffer(const UpdateOffer& offer)
{
    m_offer = offer;
    std::wstring message = firstLine(offer.notes);
    if (message.empty()) {
        message = L"Os downloads em andamento continuam depois que o app reiniciar.";
    }
    m_updateBar.Title(std::format(L"Downloader {} disponível", offer.version));
    m_updateBar.Message(message);
    m_updateBar.Severity(Controls::InfoBarSeverity::Informational);
    m_updateBar.IsOpen(true);
    m_shell.element<Controls::Button>(L"UpdateNowButton").IsEnabled(true);
    reportUpdateStatus(std::format(L"Versão {} disponível.", offer.version), true);
    // O balão da bandeja aparece uma vez por versão.
    if (m_tray && m_announcedVersion != offer.version) {
        m_announcedVersion = offer.version;
        m_tray->notify(std::format(L"Downloader {} disponível", offer.version), L"Abra o Downloader para atualizar.");
    }
}

winrt::fire_and_forget MainWindow::installUpdate()
{
    if (!m_offer || m_updateBusy) {
        co_return;
    }
    m_updateBusy = true;
    const Controls::Button button = m_shell.element<Controls::Button>(L"UpdateNowButton");
    button.IsEnabled(false);
    m_updateBar.Message(L"Baixando a atualização…");
    // Reabre do mesmo jeito que está agora: com a janela, ou só na bandeja.
    const bool startInTray = !m_shell.isVisible();
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = dispatcher();

    co_await winrt::resume_background();
    const std::function<void(int)> progress = [this, alive, queue](int percent) {
        queue.TryEnqueue([this, alive, percent] {
            const std::shared_ptr<bool> living = alive.lock();
            if (!living || !*living) {
                return;
            }
            m_updateBar.Message(std::format(L"Baixando a atualização… {}%", percent));
        });
    };
    std::wstring error;
    const bool ready = m_updater.download(progress, error) && m_updater.applyOnExit(startInTray, error);
    co_await wil::resume_foreground(queue);

    const std::shared_ptr<bool> living = alive.lock();
    if (!living || !*living) {
        co_return;
    }
    if (!ready) {
        m_updateBusy = false;
        button.IsEnabled(true);
        m_updateBar.Severity(Controls::InfoBarSeverity::Error);
        m_updateBar.Message(L"A atualização falhou: " + error);
        co_return;
    }
    // Sai normalmente (os downloads gravam o estado); o Velopack troca a versão e reabre o app.
    m_updateBar.Message(L"Reiniciando…");
    exitApp();
}

void MainWindow::reportUpdateStatus(const std::wstring& status, bool canCheck)
{
    m_updateStatus = status;
    if (!m_settingsWindow) {
        return;
    }
    m_settingsWindow->setUpdateStatus(m_installedVersion, status, canCheck);
}

}  // namespace Downloader
