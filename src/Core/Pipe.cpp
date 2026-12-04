#include "Pipe.h"

#include <windows.h>

#include <format>
#include <vector>

#pragma comment(lib, "advapi32.lib")

namespace dl {

namespace {

constexpr DWORD PIPE_BUFFER_BYTES = 64 * 1024;
constexpr DWORD READ_CHUNK_BYTES = 4096;
constexpr DWORD MAX_MESSAGE_BYTES = 1024 * 1024;
constexpr DWORD MAX_USER_NAME = 256;

std::wstring currentUserName()
{
    wchar_t name[MAX_USER_NAME + 1] = {};
    DWORD size = MAX_USER_NAME + 1;
    if (!GetUserNameW(name, &size)) {
        return L"user";
    }
    return name;
}

std::string readAll(HANDLE pipe)
{
    std::string message;
    std::vector<char> buffer(READ_CHUNK_BYTES);
    DWORD received = 0;
    while (message.size() < MAX_MESSAGE_BYTES &&
           ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &received, nullptr) && received > 0) {
        message.append(buffer.data(), received);
    }
    return message;
}

}  // namespace

std::wstring appPipeName()
{
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return std::format(L"\\\\.\\pipe\\Downloader.{}.{}", currentUserName(), session);
}

bool sendToApp(const std::string& message, std::chrono::milliseconds timeout)
{
    const std::wstring name = appPipeName();
    if (!WaitNamedPipeW(name.c_str(), static_cast<DWORD>(timeout.count()))) {
        return false;
    }
    HANDLE pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool sent = WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), &written, nullptr) &&
                      written == message.size();
    CloseHandle(pipe);
    return sent;
}

PipeServer::~PipeServer()
{
    stop();
}

void PipeServer::start(Handler handler)
{
    m_handler = std::move(handler);
    m_stopping = false;
    m_thread = std::thread(&PipeServer::serve, this);
}

void PipeServer::stop()
{
    if (!m_thread.joinable()) {
        return;
    }
    m_stopping = true;
    // Acorda o ConnectNamedPipe bloqueado com uma conexão vazia.
    sendToApp({}, std::chrono::milliseconds(1000));
    m_thread.join();
}

void PipeServer::serve()
{
    const std::wstring name = appPipeName();
    while (!m_stopping) {
        HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_INBOUND,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                       PIPE_UNLIMITED_INSTANCES, 0, PIPE_BUFFER_BYTES, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            return;
        }
        const bool connected = ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
        std::string message;
        if (connected) {
            message = readAll(pipe);
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
        if (!m_stopping && !message.empty()) {
            m_handler(message);
        }
    }
}

}  // namespace dl
