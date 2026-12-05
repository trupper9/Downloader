#ifndef DOWNLOADER_CORE_PIPE_H
#define DOWNLOADER_CORE_PIPE_H

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

namespace dl {

// Local channel per user and Windows session. This is how a second instance of the app
// and the browser extension host hand requests to the app that is already open.
std::wstring appPipeName();

// Sends a message (UTF-8) to the open app. Returns false if no app is listening.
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
