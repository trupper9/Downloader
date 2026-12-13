// DownloaderHost.exe - the "native messaging" host of the browser extension.
// The browser opens this program, sends ONE JSON message (4 bytes of length + JSON in UTF-8)
// on stdin and waits for the answer in the same format on stdout. The message is passed to the app
// through the named pipe; if the app is closed, it is opened first.

#include <windows.h>

#include <shellapi.h>

#include "Paths.h"
#include "Pipe.h"
#include "Settings.h"
#include "Text.h"

#pragma comment(lib, "shell32.lib")

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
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
// Opened by the browser, the app starts hidden in the tray.
constexpr const wchar_t* APP_ARGUMENTS = L"--tray";
// ShellExecute returns a value above 32 when it opens the program.
constexpr INT_PTR SHELL_EXECUTE_OK_ABOVE = 32;

bool readExact(HANDLE input, std::span<std::byte> buffer)
{
    size_t done = 0;

    while (done < buffer.size()) {
        const std::span<std::byte> rest = buffer.subspan(done);
        DWORD received = 0;

        if ((ReadFile(input, rest.data(), static_cast<DWORD>(rest.size()), &received, nullptr) == 0) || received == 0) {
            return false;
        }

        done += received;
    }

    return true;
}

std::optional<std::string> readMessage()
{
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    uint32_t length = 0;

    if (!readExact(input, std::as_writable_bytes(std::span(&length, 1))) || length == 0 || length > MAX_MESSAGE_BYTES) {
        return std::nullopt;
    }

    std::string message(length, '\0');

    if (!readExact(input, std::as_writable_bytes(std::span(message)))) {
        return std::nullopt;
    }

    return message;
}

void writeMessage(const std::string& json)
{
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    const auto length = static_cast<uint32_t>(json.size());
    DWORD written = 0;
    WriteFile(output, &length, sizeof(length), &written, nullptr);
    WriteFile(output, json.data(), length, &written, nullptr);
    FlushFileBuffers(output);
}

std::wstring appPath()
{
    std::wstring self(MAX_PATH, L' ');
    const DWORD length = GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size()));
    self.resize(length);

    return (std::filesystem::path(self).parent_path() / APP_EXECUTABLE).wstring();
}

bool launchApp()
{
    const std::wstring path = appPath();
    HINSTANCE result = ShellExecuteW(nullptr, L"open", path.c_str(), APP_ARGUMENTS, nullptr, SW_SHOWNORMAL);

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

// Value of a top-level string field ("key": "value"), allowing spaces.
// Enough for "action"; the app reads the full JSON.
std::string stringField(const std::string& json, std::string_view key)
{
    const std::string quotedKey = "\"" + std::string(key) + "\"";
    const size_t keyAt = json.find(quotedKey);

    if (keyAt == std::string::npos) {
        return {};
    }

    const size_t colon = json.find_first_not_of(" \t\r\n", keyAt + quotedKey.size());

    if (colon == std::string::npos || json.at(colon) != ':') {
        return {};
    }

    const size_t open = json.find_first_not_of(" \t\r\n", colon + 1);

    if (open == std::string::npos || json.at(open) != '"') {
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

// The browser passes the caller origin as an argument. allowed_origins already blocks other
// extensions; checking it again here protects against a tampered registration or another program
// opening the host directly.
bool calledByOurExtension()
{
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);

    if (arguments == nullptr) {
        return false;
    }

    const std::span<LPWSTR> all(arguments, static_cast<size_t>(count));
    // The first argument is the program itself.
    const bool allowed = count > 1 && std::ranges::any_of(all.subspan(1), [](const wchar_t* argument) {
                             return std::wstring_view(argument) == dl::EXTENSION_ORIGIN;
                         });

    LocalFree(static_cast<HLOCAL>(arguments));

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

    for (const std::wstring& item : items) {
        if (&item != &items.front()) {
            json += ",";
        }

        json += jsonString(item);
    }

    return json + "]";
}

// What the extension needs from the Options to decide by itself what to capture.
std::string configReply()
{
    const dl::Settings settings = dl::loadSettings(dl::settingsFilePath());

    return R"({"ok":true,"captureTypes":)" + jsonList(settings.captureExtensions) + R"(,"ignoredSites":)" +
           jsonList(settings.ignoredSites) + R"(,"browserLinks":)" + jsonList(settings.browserLinks) +
           R"(,"preventKeys":)" + std::to_string(settings.preventCaptureKeys) + R"(,"forceKeys":)" +
           std::to_string(settings.forceCaptureKeys) + R"(,"captureMenu":)" + jsonBool(settings.captureContextMenu) +
           "}";
}

std::string reply(bool ok, std::string_view error)
{
    if (ok) {
        return R"({"ok":true})";
    }

    return std::string(R"({"ok":false,"error":)") + jsonString(dl::fromUtf8(error)) + "}";
}

} // namespace

int WINAPI wWinMain([[maybe_unused]] HINSTANCE hInstance, [[maybe_unused]] HINSTANCE hPrevInstance,
                    [[maybe_unused]] PWSTR lpCmdLine, [[maybe_unused]] int nShowCmd)
{
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    // The browser starts the host inside the install folder; staying there keeps it in use during an update.
    dl::leaveStartFolder();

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
