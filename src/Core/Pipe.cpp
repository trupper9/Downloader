#include "Pipe.h"

#include <windows.h>

#include <sddl.h>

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

// O servidor não pode se passar pelo cliente (impersonation): só descobre quem ele é.
constexpr DWORD CLIENT_FLAGS = SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION;

std::wstring currentUserName()
{
    wchar_t name[MAX_USER_NAME + 1] = {};
    DWORD size = MAX_USER_NAME + 1;

    if (!GetUserNameW(name, &size)) {
        return L"user";
    }

    return name;
}

// SID ("S-1-5-21-...") do dono do token, ou vazio se não der para ler.
std::wstring tokenUserSid(HANDLE token)
{
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);

    if (size == 0) {
        return {};
    }

    // Room for the TOKEN_USER plus the SID that follows it, in whole TOKEN_USER elements.
    std::vector<TOKEN_USER> buffer((size + sizeof(TOKEN_USER) - 1) / sizeof(TOKEN_USER));
    const DWORD capacity = static_cast<DWORD>(buffer.size() * sizeof(TOKEN_USER));

    if (!GetTokenInformation(token, TokenUser, buffer.data(), capacity, &size)) {
        return {};
    }

    wchar_t* text = nullptr;

    if (!ConvertSidToStringSidW(buffer.front().User.Sid, &text)) {
        return {};
    }

    std::wstring sid(text);
    LocalFree(text);

    return sid;
}

std::wstring processUserSid(HANDLE process)
{
    HANDLE token = nullptr;

    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) {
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

// Quem atende o pipe precisa ser do mesmo usuário: outro usuário da máquina poderia criar um
// pipe com o nome do nosso antes do app abrir e receber os pedidos (com os cookies do navegador).
bool serverIsCurrentUser(HANDLE pipe)
{
    ULONG serverProcessId = 0;

    if (!GetNamedPipeServerProcessId(pipe, &serverProcessId)) {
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

// DACL só com o usuário atual e o SYSTEM: outros usuários nem conseguem abrir o pipe.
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
    const std::wstring name = std::format(L"\\\\.\\pipe\\Downloader.{}.{}", currentUserName(), session);

    // Com uma pasta de dados própria (testes), o canal também é próprio: um app de teste nunca
    // entrega pedidos ao Downloader que o usuário está usando, nem recebe os dele.
    wchar_t dataDirectory[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(L"DOWNLOADER_DATA_DIR", dataDirectory, MAX_PATH);

    if (length == 0 || length >= MAX_PATH) {
        return name;
    }

    return std::format(L"{}.{:x}", name, std::hash<std::wstring>{}(std::wstring(dataDirectory, length)));
}

bool sendToApp(const std::string& message, std::chrono::milliseconds timeout)
{
    const std::wstring name = appPipeName();

    if (!WaitNamedPipeW(name.c_str(), static_cast<DWORD>(timeout.count()))) {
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
    OwnerOnlySecurity security;

    // A primeira instância falha se outro processo já tem esse nome: melhor não servir do que
    // dividir o canal com quem chegou antes.
    HANDLE pipe = createInstance(name, security, FILE_FLAG_FIRST_PIPE_INSTANCE);

    while (!m_stopping && pipe != INVALID_HANDLE_VALUE) {
        const bool connected = ConnectNamedPipe(pipe, nullptr) || clientAlreadyCame(GetLastError());
        std::string message;

        if (connected) {
            message = readAll(pipe);
        }

        // A próxima instância nasce antes de esta fechar: o nome nunca fica livre para outro processo.
        const HANDLE next = createInstance(name, security, 0);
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
