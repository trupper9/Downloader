#include "Pipe.h"

#include "Environment.h"

#include <windows.h>

#include <sddl.h>

#include <exception>
#include <format>
#include <functional>
#include <vector>

#pragma comment(lib, "advapi32.lib")

namespace dl {

namespace {

constexpr DWORD PIPE_BUFFER_BYTES = 64 * 1024;
constexpr DWORD READ_CHUNK_BYTES = 4096;
constexpr DWORD MAX_MESSAGE_BYTES = 1024 * 1024;
constexpr DWORD MAX_USER_NAME = 256;
constexpr DWORD PIPE_MODE = PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS;

// The server cannot act as the client (impersonation): it can only find out who it is.
constexpr DWORD CLIENT_FLAGS = SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION;

std::wstring currentUserName()
{
    std::wstring name(MAX_USER_NAME + 1, L'\0');
    DWORD size = MAX_USER_NAME + 1;

    if (GetUserNameW(name.data(), &size) == 0) {
        return L"user";
    }

    // The size includes the final zero.
    name.resize(size - 1);

    return name;
}

// SID ("S-1-5-21-...") of the token owner, or empty if it cannot be read.
std::wstring tokenUserSid(HANDLE token)
{
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);

    if (size == 0) {
        return {};
    }

    // Room for the TOKEN_USER plus the SID that follows it, in whole TOKEN_USER elements.
    std::vector<TOKEN_USER> buffer((size + sizeof(TOKEN_USER) - 1) / sizeof(TOKEN_USER));
    const auto capacity = static_cast<DWORD>(buffer.size() * sizeof(TOKEN_USER));

    if (GetTokenInformation(token, TokenUser, buffer.data(), capacity, &size) == 0) {
        return {};
    }

    wchar_t* text = nullptr;

    if (ConvertSidToStringSidW(buffer.front().User.Sid, &text) == 0) {
        return {};
    }

    std::wstring sid(text);
    LocalFree(text);

    return sid;
}

std::wstring processUserSid(HANDLE process)
{
    HANDLE token = nullptr;

    if (OpenProcessToken(process, TOKEN_QUERY, &token) == 0) {
        return {};
    }

    std::wstring sid = tokenUserSid(token);
    CloseHandle(token);

    return sid;
}

std::wstring currentUserSid()
{
    return processUserSid(GetCurrentProcess());
}

// The pipe server must be the same user: another user of the machine could create a
// pipe with our name before the app opens and receive the requests (with the browser cookies).
bool serverIsCurrentUser(HANDLE pipe)
{
    ULONG serverProcessId = 0;

    if (GetNamedPipeServerProcessId(pipe, &serverProcessId) == 0) {
        return false;
    }

    HANDLE server = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, serverProcessId);

    if (server == nullptr) {
        return false;
    }

    const std::wstring serverSid = processUserSid(server);
    CloseHandle(server);

    return !serverSid.empty() && serverSid == currentUserSid();
}

// DACL with only the current user and SYSTEM: other users cannot even open the pipe.
class OwnerOnlySecurity {
public:
    OwnerOnlySecurity()
    {
        const std::wstring sid = currentUserSid();

        if (sid.empty()) {
            return;
        }

        const std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;" + sid + L")";
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &m_descriptor, nullptr);
        m_attributes.nLength = sizeof(m_attributes);
        m_attributes.lpSecurityDescriptor = m_descriptor;
        m_attributes.bInheritHandle = FALSE;
    }

    ~OwnerOnlySecurity()
    {
        LocalFree(m_descriptor);
    }

    OwnerOnlySecurity(const OwnerOnlySecurity&) = delete;
    OwnerOnlySecurity& operator=(const OwnerOnlySecurity&) = delete;
    OwnerOnlySecurity(OwnerOnlySecurity&&) = delete;
    OwnerOnlySecurity& operator=(OwnerOnlySecurity&&) = delete;

    SECURITY_ATTRIBUTES* attributes()
    {
        if (m_descriptor == nullptr) {
            return nullptr;
        }

        return &m_attributes;
    }

private:
    PSECURITY_DESCRIPTOR m_descriptor = nullptr;
    SECURITY_ATTRIBUTES m_attributes{};
};

HANDLE createInstance(const std::wstring& name, OwnerOnlySecurity& security, DWORD extraFlags)
{
    return CreateNamedPipeW(name.c_str(), PIPE_ACCESS_INBOUND | extraFlags, PIPE_MODE, PIPE_UNLIMITED_INSTANCES, 0,
                            PIPE_BUFFER_BYTES, 0, security.attributes());
}

// A client may connect to the waiting instance before ConnectNamedPipe runs. If it already wrote
// and closed, Windows answers ERROR_NO_DATA, but what it wrote is still in the pipe to be read.
bool clientAlreadyCame(DWORD error)
{
    return error == ERROR_PIPE_CONNECTED || error == ERROR_NO_DATA;
}

std::string readAll(HANDLE pipe)
{
    std::string message;
    std::vector<char> buffer(READ_CHUNK_BYTES);
    DWORD received = 0;

    while (message.size() < MAX_MESSAGE_BYTES &&
           (ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &received, nullptr) != 0) &&
           received > 0) {
        message.append(buffer.data(), received);
    }

    return message;
}

}  // namespace

std::wstring appPipeName()
{
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    std::wstring name = std::format(L"\\\\.\\pipe\\Downloader.{}.{}", currentUserName(), session);

    // With its own data folder (tests), the channel is its own too: a test app never
    // hands requests to the Downloader the user is using, nor receives its requests.
    const std::wstring dataDirectory = environmentValue(L"DOWNLOADER_DATA_DIR");

    if (dataDirectory.empty()) {
        return name;
    }

    return std::format(L"{}.{:x}", name, std::hash<std::wstring>{}(dataDirectory));
}

bool sendToApp(const std::string& message, std::chrono::milliseconds timeout)
{
    const std::wstring name = appPipeName();

    if (WaitNamedPipeW(name.c_str(), static_cast<DWORD>(timeout.count())) == 0) {
        return false;
    }

    HANDLE pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, CLIENT_FLAGS, nullptr);

    if (pipe == INVALID_HANDLE_VALUE) {
        return false;
    }

    if (!serverIsCurrentUser(pipe)) {
        CloseHandle(pipe);
        return false;
    }

    DWORD written = 0;
    const bool sent = (WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), &written, nullptr) != 0) &&
                      written == message.size();
    CloseHandle(pipe);

    return sent;
}

PipeServer::~PipeServer()
{
    // A destructor must not throw; stopping can only fail on memory or thread errors.
    try {
        stop();
    } catch (const std::exception&) {
        return;
    }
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

    // Wakes the blocked ConnectNamedPipe with an empty connection.
    sendToApp({}, std::chrono::milliseconds(1000));
    m_thread.join();
}

void PipeServer::serve()
{
    const std::wstring name = appPipeName();
    OwnerOnlySecurity security;

    // The first instance fails if another process already has this name: better not to serve than
    // to share the channel with whoever came first.
    HANDLE pipe = createInstance(name, security, FILE_FLAG_FIRST_PIPE_INSTANCE);

    while (!m_stopping && pipe != INVALID_HANDLE_VALUE) {
        const bool connected = (ConnectNamedPipe(pipe, nullptr) != 0) || clientAlreadyCame(GetLastError());
        std::string message;

        if (connected) {
            message = readAll(pipe);
        }

        // The next instance is created before this one closes: the name is never free for another process.
        HANDLE next = createInstance(name, security, 0);
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
        pipe = next;

        if (!m_stopping && !message.empty()) {
            m_handler(message);
        }
    }

    if (pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(pipe);
    }
}

}  // namespace dl
