#ifndef DOWNLOADER_CORE_EXTERNAL_TOOL_H
#define DOWNLOADER_CORE_EXTERNAL_TOOL_H

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace dl {

// Programs the video downloads can use when the user has them: FFmpeg joins audio and video,
// yt-dlp reads sites with their own streaming (YouTube and others).
enum class Tool { Ffmpeg, YtDlp };

// Full path of the tool: the one set in the Options when it exists, otherwise the PATH, the WinGet
// links folder and the "tools" folder next to the app. Empty when not found.
std::wstring findTool(Tool tool, const std::wstring& configuredPath = L"");

// The command that installs the tool with WinGet, to show to the user.
std::wstring installCommand(Tool tool);

struct ToolRun
{
    std::wstring executable;
    std::vector<std::wstring> arguments;
    std::wstring workingDirectory;
};

struct ToolResult
{
    bool started = false;
    bool cancelled = false;
    unsigned long exitCode = 0;
    std::wstring lastLines; // the end of what it printed, for the error message
};

// Runs the tool hidden (no window), with output and errors as UTF-8 lines for `onLine`. When
// `cancelled` turns true the tool and everything it started are stopped.
ToolResult runTool(const ToolRun& run, const std::atomic<bool>& cancelled,
                   const std::function<void(const std::wstring& line)>& onLine);

// One argument quoted the way CommandLineToArgvW reads it back.
std::wstring quoteArgument(const std::wstring& argument);

} // namespace dl

#endif // DOWNLOADER_CORE_EXTERNAL_TOOL_H
