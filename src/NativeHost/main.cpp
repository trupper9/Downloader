// DownloaderHost.exe — host de "native messaging" da extensão do navegador.
// O navegador abre este programa, manda UMA mensagem JSON (4 bytes de tamanho + JSON em UTF-8)
// pelo stdin e espera a resposta no mesmo formato pelo stdout. A mensagem é repassada ao app
// pelo named pipe; se o app estiver fechado, ele é aberto antes.

#include "Paths.h"
#include "Pipe.h"
#include "Settings.h"
#include "Text.h"

#include <windows.h>
#include <shellapi.h>

#pragma comment(lib, "shell32.lib")

#include <bit>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>

namespace {

constexpr uint32_t MAX_MESSAGE_BYTES = 1024 * 1024;
constexpr std::chrono::milliseconds QUICK_TIMEOUT{500};
constexpr std::chrono::milliseconds RETRY_INTERVAL{250};
constexpr std::chrono::seconds APP_START_TIMEOUT{15};
constexpr std::string_view PING_ACTION = "ping";
constexpr std::string_view CONFIG_ACTION = "config";
constexpr std::wstring_view APP_EXECUTABLE = L"Downloader.exe";
// Aberto pelo navegador, o app começa escondido na bandeja.
constexpr wchar_t APP_ARGUMENTS[] = L"--tray";
// ShellExecute devolve um valor maior que 32 quando consegue abrir o programa.
constexpr INT_PTR SHELL_EXECUTE_OK_ABOVE = 32;

bool readExact(HANDLE input, void* buffer, uint32_t size)
{
    auto* bytes = static_cast<uint8_t*>(buffer);
    uint32_t done = 0;

    while (done < size) {
        DWORD received = 0;

        if (!ReadFile(input, bytes + done, size - done, &received, nullptr) || received == 0) {
            return false;
        }

        done += received;
    }

    return true;
}

std::optional<std::string> readMessage()
{
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    uint32_t length = 0;

    if (!readExact(input, &length, sizeof(length)) || length == 0 || length > MAX_MESSAGE_BYTES) {
        return std::nullopt;
    }

    std::string message(length, '\0');

    if (!readExact(input, message.data(), length)) {
        return std::nullopt;
    }

    return message;
}

void writeMessage(const std::string& json)
{
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    const auto length = static_cast<uint32_t>(json.size());
    DWORD written = 0;
    WriteFile(output, &length, sizeof(length), &written, nullptr);
    WriteFile(output, json.data(), length, &written, nullptr);
    FlushFileBuffers(output);
}

std::wstring appPath()
{
    wchar_t self[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, self, MAX_PATH);

    return (std::filesystem::path(self).parent_path() / APP_EXECUTABLE).wstring();
}

bool launchApp()
{
    const std::wstring path = appPath();
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", path.c_str(), APP_ARGUMENTS, nullptr, SW_SHOWNORMAL);

    return std::bit_cast<INT_PTR>(result) > SHELL_EXECUTE_OK_ABOVE;
}

bool deliver(const std::string& message)
{
    if (dl::sendToApp(message, QUICK_TIMEOUT)) {
        return true;
    }

    if (!launchApp()) {
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + APP_START_TIMEOUT;

    while (std::chrono::steady_clock::now() < deadline) {
        if (dl::sendToApp(message, QUICK_TIMEOUT)) {
            return true;
        }

        std::this_thread::sleep_for(RETRY_INTERVAL);
    }

    return false;
}

// Valor de um campo string de primeiro nível ("chave": "valor"), aceitando espaços.
// Basta para o "action"; o JSON completo é interpretado pelo app.
std::string stringField(const std::string& json, std::string_view key)
{
    const std::string quotedKey = "\"" + std::string(key) + "\"";
    const size_t keyAt = json.find(quotedKey);

    if (keyAt == std::string::npos) {
        return {};
    }

    const size_t colon = json.find_first_not_of(" \t\r\n", keyAt + quotedKey.size());

    if (colon == std::string::npos || json[colon] != ':') {
        return {};
    }

    const size_t open = json.find_first_not_of(" \t\r\n", colon + 1);

    if (open == std::string::npos || json[open] != '"') {
        return {};
    }

    const size_t close = json.find('"', open + 1);

    if (close == std::string::npos) {
        return {};
    }

    return json.substr(open + 1, close - open - 1);
}

std::string jsonString(const std::wstring& text)
{
    return "\"" + dl::jsonEscaped(text) + "\"";
}

// O navegador passa a origem de quem chamou como argumento. allowed_origins já barra as outras
// extensões; conferir aqui de novo protege contra um registro adulterado ou outro programa
// abrindo o host direto.
bool calledByOurExtension()
{
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    bool allowed = false;

    for (int i = 1; i < count; ++i) {
        allowed = allowed || std::wstring_view(arguments[i]) == dl::EXTENSION_ORIGIN;
    }

    LocalFree(arguments);

    return allowed;
}

std::string jsonBool(bool value)
{
    if (value) {
        return "true";
    }

    return "false";
}

std::string jsonList(const std::vector<std::wstring>& items)
{
    std::string json = "[";

    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            json += ",";
        }

        json += jsonString(items[i]);
    }

    return json + "]";
}

// O que a extensão precisa das Opções para decidir sozinha o que capturar.
std::string configReply()
{
    const dl::Settings settings = dl::loadSettings(dl::settingsFilePath());

    return "{\"ok\":true,\"captureTypes\":" + jsonList(settings.captureExtensions) +
           ",\"ignoredSites\":" + jsonList(settings.ignoredSites) +
           ",\"preventKeys\":" + std::to_string(settings.preventCaptureKeys) +
           ",\"forceKeys\":" + std::to_string(settings.forceCaptureKeys) +
           ",\"captureMenu\":" + jsonBool(settings.captureContextMenu) + "}";
}

std::string reply(bool ok, std::string_view error)
{
    if (ok) {
        return R"({"ok":true})";
    }

    return std::string(R"({"ok":false,"error":)") + jsonString(dl::fromUtf8(error)) + "}";
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);

    if (!calledByOurExtension()) {
        writeMessage(reply(false, "origin not allowed"));
        return 1;
    }

    const std::optional<std::string> message = readMessage();

    if (!message) {
        writeMessage(reply(false, "invalid message"));
        return 1;
    }

    if (stringField(*message, "action") == CONFIG_ACTION) {
        writeMessage(configReply());
        return 0;
    }

    if (stringField(*message, "action") == PING_ACTION) {
        writeMessage(reply(true, ""));
        return 0;
    }

    const bool delivered = deliver(*message);
    writeMessage(reply(delivered, "could not open Downloader"));

    return 0;
}
