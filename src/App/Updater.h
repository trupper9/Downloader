#ifndef DOWNLOADER_APP_UPDATER_H
#define DOWNLOADER_APP_UPDATER_H

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace Downloader {

struct UpdateOffer {
    std::wstring version;
    std::wstring notes;  // markdown da release
};

// Instalador e atualizações via Velopack (releases do GitHub). Só funciona no app instalado pelo
// Setup; na build de desenvolvimento isInstalled() é falso e nada é tentado.
// check/download/apply bloqueiam (rede e disco): chame fora da thread da janela.
class Updater {
public:
    Updater();
    ~Updater();
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    bool isInstalled() const;
    std::wstring currentVersion() const;

    std::optional<UpdateOffer> check(std::wstring& error);
    bool download(const std::function<void(int percent)>& progress, std::wstring& error);
    // Agenda a troca de versão para quando o app fechar e reabre em seguida. Depois disso,
    // o chamador precisa sair do app (o Velopack espera até 60 s).
    bool applyOnExit(bool startInTray, std::wstring& error);

private:
    struct State;
    std::unique_ptr<State> m_state;
    mutable std::mutex m_mutex;
};

// Versão desta build ("0.0.0-dev" fora do pacote).
std::wstring appVersion();

// Primeira coisa do wWinMain: trata os hooks do instalador (--veloapp-install, -updated,
// -uninstall). Nesses casos o processo faz o serviço e termina aqui mesmo.
void runInstallerHooks();

}  // namespace Downloader

#endif  // DOWNLOADER_APP_UPDATER_H
