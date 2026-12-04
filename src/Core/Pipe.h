#ifndef DOWNLOADER_CORE_PIPE_H
#define DOWNLOADER_CORE_PIPE_H

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

namespace dl {

// Canal local por usuário e sessão do Windows. É assim que uma segunda instância do app
// e o host da extensão do navegador entregam pedidos ao app que já está aberto.
std::wstring appPipeName();

// Envia uma mensagem (UTF-8) ao app aberto. Retorna false se não há app escutando.
bool sendToApp(const std::string& message, std::chrono::milliseconds timeout);

class PipeServer {
public:
    using Handler = std::function<void(const std::string& message)>;

    PipeServer() = default;
    ~PipeServer();
    PipeServer(const PipeServer&) = delete;
    PipeServer& operator=(const PipeServer&) = delete;

    void start(Handler handler);
    void stop();

private:
    void serve();

    Handler m_handler;
    std::atomic<bool> m_stopping{false};
    std::thread m_thread;
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_PIPE_H
