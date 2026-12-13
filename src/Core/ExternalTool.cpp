#include "ExternalTool.h"

#include <algorithm>
#include <array>
#include <memory>
#include <span>
#include <thread>

#include <windows.h>

#include "Http.h"
#include "PartFile.h"
#include "Text.h"

#pragma comment(lib, "advapi32.lib")

namespace dl {

namespace {

constexpr DWORD WAIT_STEP_MS = 200;
constexpr DWORD READ_BYTES = 4096;
constexpr size_t KEPT_LINES = 12;
constexpr size_t MAX_LINE_BYTES = size_t{64} * 1024;
constexpr std::wstring_view ENVIRONMENT_KEY = L"Environment";
constexpr std::wstring_view SYSTEM_ENVIRONMENT_KEY =
    L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";

struct ToolInfo
{
    std::wstring_view fileName;
    std::wstring_view wingetId;
};

ToolInfo infoOf(Tool tool)
{
    if (tool == Tool::Ffmpeg) {
        return {.fileName = L"ffmpeg.exe", .wingetId = L"Gyan.FFmpeg"};
    }

    return {.fileName = L"yt-dlp.exe", .wingetId = L"yt-dlp.yt-dlp"};
}

struct HandleCloser
{
    void operator()(HANDLE handle) const
    {
        if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
    }
};

using Handle = std::unique_ptr<void, HandleCloser>;

std::wstring expanded(const std::wstring& text)
{
    const DWORD needed = ExpandEnvironmentStringsW(text.c_str(), nullptr, 0);

    if (needed == 0) {
        return text;
    }

    std::wstring result(needed, L'\0');
    const DWORD written = ExpandEnvironmentStringsW(text.c_str(), result.data(), needed);

    if (written == 0) {
        return text;
    }

    result.resize(wcsnlen(result.c_str(), result.size()));

    return result;
}

std::wstring registryText(HKEY root, const std::wstring& subKey, const wchar_t* name)
{
    DWORD size = 0;

    if (RegGetValueW(root, subKey.c_str(), name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, nullptr,
                     &size) != ERROR_SUCCESS) {
        return L"";
    }

    std::wstring value(size / sizeof(wchar_t), L'\0');

    if (RegGetValueW(root, subKey.c_str(), name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr,
                     value.data(), &size) != ERROR_SUCCESS) {
        return L"";
    }

    value.resize(wcsnlen(value.c_str(), value.size()));

    return value;
}

std::wstring environmentText(const wchar_t* name)
{
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);

    if (needed == 0) {
        return L"";
    }

    std::wstring value(needed, L'\0');
    value.resize(GetEnvironmentVariableW(name, value.data(), needed));

    return value;
}

std::vector<std::wstring> splitPathList(const std::wstring& list)
{
    std::vector<std::wstring> folders;
    size_t start = 0;

    while (start <= list.size()) {
        const size_t end = list.find(L';', start);
        const size_t stop = std::min(end, list.size());
        const std::wstring folder = trim(std::wstring_view(list).substr(start, stop - start));

        if (!folder.empty()) {
            folders.push_back(folder);
        }

        if (end == std::wstring::npos) {
            break;
        }

        start = end + 1;
    }

    return folders;
}

std::wstring moduleFolder()
{
    std::wstring path(MAX_PATH, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));

    return path.substr(0, path.find_last_of(L"\\/"));
}

// Where to look, in order. The PATH saved in the registry counts too: a tool installed after the app
// started is found without restarting it.
std::vector<std::wstring> searchFolders()
{
    std::vector<std::wstring> folders;
    folders.push_back(joinPath(moduleFolder(), L"tools"));

    for (const std::wstring& folder : splitPathList(environmentText(L"PATH"))) {
        folders.push_back(folder);
    }

    for (const std::wstring& folder :
         splitPathList(registryText(HKEY_CURRENT_USER, std::wstring(ENVIRONMENT_KEY), L"Path"))) {
        folders.push_back(folder);
    }

    for (const std::wstring& folder :
         splitPathList(registryText(HKEY_LOCAL_MACHINE, std::wstring(SYSTEM_ENVIRONMENT_KEY), L"Path"))) {
        folders.push_back(folder);
    }

    folders.push_back(environmentText(L"LOCALAPPDATA") + L"\\Microsoft\\WinGet\\Links");

    return folders;
}

void keepLine(std::vector<std::wstring>& kept, const std::wstring& line)
{
    if (line.empty()) {
        return;
    }

    kept.push_back(line);

    if (kept.size() > KEPT_LINES) {
        kept.erase(kept.begin());
    }
}

// Adds what was read to the line being built; every \n or \r ends a line (progress bars rewrite theirs).
void splitLines(std::span<const char> chunk, std::string& pending, const std::function<void()>& flush)
{
    for (const char character : chunk) {
        if (character == '\n' || character == '\r') {
            flush();
            continue;
        }

        if (pending.size() < MAX_LINE_BYTES) {
            pending.push_back(character);
        }
    }
}

// Reads the pipe until the tool closes it.
void readLines(HANDLE pipe, const std::function<void(const std::wstring&)>& onLine, std::vector<std::wstring>& kept)
{
    std::array<char, READ_BYTES> buffer{};
    std::string pending;
    DWORD read = 0;

    const std::function<void()> flush = [&pending, &onLine, &kept] {
        const std::wstring line = trim(fromUtf8(pending));
        pending.clear();
        keepLine(kept, line);

        if (!line.empty() && onLine) {
            onLine(line);
        }
    };

    while (ReadFile(pipe, buffer.data(), READ_BYTES, &read, nullptr) != 0 && read > 0) {
        splitLines(std::span<const char>(buffer.data(), read), pending, flush);
    }

    flush();
}

std::wstring joinedLines(const std::vector<std::wstring>& lines)
{
    std::wstring text;

    for (const std::wstring& line : lines) {
        if (!text.empty()) {
            text += L"\n";
        }

        text += line;
    }

    return text;
}

std::wstring commandLine(const ToolRun& run)
{
    std::wstring line = quoteArgument(run.executable);

    for (const std::wstring& argument : run.arguments) {
        line += L" " + quoteArgument(argument);
    }

    return line;
}

// The job closes the tool and its children together (yt-dlp starts FFmpeg) when cancelled or when the app
// ends without waiting.
Handle createKillJob()
{
    Handle job(CreateJobObjectW(nullptr, nullptr));

    if (!job) {
        return job;
    }

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    return job;
}

struct HeapMemory
{
    void operator()(void* memory) const { HeapFree(GetProcessHeap(), 0, memory); }
};

} // namespace

std::wstring findTool(Tool tool, const std::wstring& configuredPath)
{
    if (!configuredPath.empty() && fileExists(configuredPath)) {
        return configuredPath;
    }

    const std::wstring fileName(infoOf(tool).fileName);

    for (const std::wstring& folder : searchFolders()) {
        const std::wstring candidate = joinPath(expanded(folder), fileName);

        if (fileExists(candidate)) {
            return candidate;
        }
    }

    return L"";
}

std::wstring installCommand(Tool tool)
{
    return L"winget install " + std::wstring(infoOf(tool).wingetId);
}

std::wstring quoteArgument(const std::wstring& argument)
{
    if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) {
        return argument;
    }

    std::wstring quoted = L"\"";
    size_t backslashes = 0;

    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }

        if (character == L'"') {
            quoted.append((backslashes * 2) + 1, L'\\');
            quoted.push_back(L'"');
            backslashes = 0;
            continue;
        }

        quoted.append(backslashes, L'\\');
        quoted.push_back(character);
        backslashes = 0;
    }

    quoted.append(backslashes * 2, L'\\');
    quoted.push_back(L'"');

    return quoted;
}

ToolResult runTool(const ToolRun& run, const std::atomic<bool>& cancelled,
                   const std::function<void(const std::wstring& line)>& onLine)
{
    ToolResult result;
    SECURITY_ATTRIBUTES inherit{
        .nLength = sizeof(SECURITY_ATTRIBUTES), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE};
    HANDLE readEnd = nullptr;
    HANDLE writeEnd = nullptr;

    if (CreatePipe(&readEnd, &writeEnd, &inherit, 0) == 0) {
        result.lastLines = describeSystemError(GetLastError());
        return result;
    }

    Handle reader(readEnd);
    Handle writer(writeEnd);
    SetHandleInformation(reader.get(), HANDLE_FLAG_INHERIT, 0);
    Handle input(
        CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr));

    // Only the two pipe ends go to the tool: no other handle of the app leaks into it.
    std::array<HANDLE, 2> inherited = {writer.get(), input.get()};
    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    const std::unique_ptr<void, HeapMemory> attributeMemory(HeapAlloc(GetProcessHeap(), 0, attributeSize));

    if (!attributeMemory) {
        result.lastLines = describeSystemError(ERROR_NOT_ENOUGH_MEMORY);
        return result;
    }

    auto* attributes = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeMemory.get());

    if (InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize) == 0) {
        result.lastLines = describeSystemError(GetLastError());
        return result;
    }

    UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, static_cast<void*>(inherited.data()),
                              sizeof(HANDLE) * inherited.size(), nullptr, nullptr);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input.get();
    startup.StartupInfo.hStdOutput = writer.get();
    startup.StartupInfo.hStdError = writer.get();
    startup.lpAttributeList = attributes;

    // yt-dlp is Python: without this it prints in the console code page and accents come out wrong.
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

    std::wstring line = commandLine(run);
    const wchar_t* folder = nullptr;

    if (!run.workingDirectory.empty()) {
        folder = run.workingDirectory.c_str();
    }

    PROCESS_INFORMATION process{};
    const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT;
    const BOOL created = CreateProcessW(run.executable.c_str(), line.data(), nullptr, nullptr, TRUE, flags, nullptr,
                                        folder, &startup.StartupInfo, &process);
    DeleteProcThreadAttributeList(attributes);

    if (created == 0) {
        result.lastLines = describeSystemError(GetLastError());
        return result;
    }

    const Handle processHandle(process.hProcess);
    const Handle threadHandle(process.hThread);
    const Handle job = createKillJob();

    if (job) {
        AssignProcessToJobObject(job.get(), processHandle.get());
    }

    ResumeThread(threadHandle.get());
    result.started = true;
    // Our copy of the write end must close, or the reader never sees the end of the output.
    writer.reset();
    input.reset();

    std::vector<std::wstring> kept;
    std::thread readerThread([&reader, &onLine, &kept] { readLines(reader.get(), onLine, kept); });

    while (WaitForSingleObject(processHandle.get(), WAIT_STEP_MS) == WAIT_TIMEOUT) {
        if (!cancelled) {
            continue;
        }

        result.cancelled = true;

        if (job) {
            TerminateJobObject(job.get(), 1);
            continue;
        }

        TerminateProcess(processHandle.get(), 1);
    }

    readerThread.join();
    GetExitCodeProcess(processHandle.get(), &result.exitCode);
    result.lastLines = joinedLines(kept);

    return result;
}

} // namespace dl
