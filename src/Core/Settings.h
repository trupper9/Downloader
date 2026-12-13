#ifndef DOWNLOADER_CORE_SETTINGS_H
#define DOWNLOADER_CORE_SETTINGS_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dl {

constexpr int DEFAULT_MAX_CONCURRENT = 3;
constexpr int MIN_CONCURRENT = 1;
constexpr int MAX_CONCURRENT = 16;
constexpr int SETTINGS_DEFAULT_CONNECTIONS = 8;
constexpr int DEFAULT_RETRY_ATTEMPTS = 10; // 0 = try forever
constexpr int DEFAULT_RETRY_SECONDS = 5;
constexpr uint64_t DEFAULT_QUOTA_MEGABYTES = 200;
constexpr int DEFAULT_QUOTA_HOURS = 5;
constexpr int DEFAULT_PROXY_PORT = 8080;

// Keys that, held while clicking a link, change the browser capture (bits that combine).
constexpr int KEY_NONE = 0;
constexpr int KEY_ALT = 1;
constexpr int KEY_CTRL = 2;
constexpr int KEY_SHIFT = 4;

constexpr int DEFAULT_BACKGROUND_OPACITY = 30; // % of the solid background over the glass

// A link already in the list: ask, number the new file,
// overwrite the existing file, or show the existing one (finished) / resume it.
enum class DuplicatePolicy { Ask, Rename, Overwrite, ShowExisting };
enum class AppTheme { System, Light, Dark };
enum class ProxyMode { System, None, Http, Socks };

struct Category
{
    std::wstring name;
    std::vector<std::wstring> extensions; // no dot, lower case: "zip", "rar"
    std::wstring directory;
};

struct ServerConnections
{
    std::wstring host; // accepts a wildcard: *.example.com
    int connections = 1;
};

struct SiteLogin
{
    std::wstring site; // host or host/path; accepts a wildcard
    std::wstring user;
    std::wstring password; // plain text in memory; protected by Windows (DPAPI) on disk
};

struct Settings
{
    // General
    bool startWithWindows = false;
    std::wstring language;    // "pt-BR", "es"...; empty = the Windows language
    bool checkUpdates = true; // look for new versions at start and every few hours
    bool watchClipboard = false;
    int preventCaptureKeys = KEY_ALT;
    int forceCaptureKeys = KEY_ALT | KEY_SHIFT;
    bool captureContextMenu = false; // "Save as" from the browser right-click menu

    // File types
    std::vector<std::wstring> captureExtensions;
    std::vector<std::wstring> ignoredSites;
    std::vector<std::wstring> browserLinks; // links the browser always keeps (never captured)

    // Saving
    std::wstring defaultDirectory; // "General" category
    std::vector<Category> categories;
    std::wstring tempDirectory; // empty = parts stay next to the final file
    bool useServerTime = false;

    // Downloads
    bool showCompletedWindow = true;
    bool showProgressWindow = true; // open the progress window when a download starts
    DuplicatePolicy duplicates = DuplicatePolicy::Ask;
    std::wstring manualUserAgent;
    std::wstring ffmpegPath; // videos: empty = look for it (PATH, WinGet)
    std::wstring ytDlpPath;
    int retryAttempts = DEFAULT_RETRY_ATTEMPTS;
    int retrySeconds = DEFAULT_RETRY_SECONDS;
    int maxConcurrent = DEFAULT_MAX_CONCURRENT;
    uint64_t speedLimitBytes = 0;

    // Connection
    int connectionsPerDownload = SETTINGS_DEFAULT_CONNECTIONS;
    std::vector<ServerConnections> serverConnections;
    bool quotaEnabled = false;
    uint64_t quotaMegabytes = DEFAULT_QUOTA_MEGABYTES;
    int quotaHours = DEFAULT_QUOTA_HOURS;

    // Sounds
    bool playSounds = true;
    std::wstring completedSound; // empty = the default Windows sound
    std::wstring failedSound;

    // Appearance (like Windows Terminal: acrylic glass + a background with adjustable opacity)
    AppTheme theme = AppTheme::System;
    bool acrylicEnabled = true;
    int backgroundOpacity = DEFAULT_BACKGROUND_OPACITY;
    bool glassWhenInactive = true; // keep the glass when the window is not focused

    // Network and accounts
    std::vector<SiteLogin> logins;
    ProxyMode proxyMode = ProxyMode::System;
    std::wstring proxyHost;
    int proxyPort = DEFAULT_PROXY_PORT;
};

Settings defaultSettings();
Settings loadSettings(const std::wstring& path);
bool saveSettings(const std::wstring& path, const Settings& settings);

// Rules derived from the settings.
std::wstring extensionOf(const std::wstring& fileName); // "Video.MP4" -> "mp4"
std::optional<Category> categoryFor(const Settings& settings, const std::wstring& fileName);
std::optional<Category> categoryNamed(const Settings& settings, const std::wstring& name);
std::wstring directoryFor(const Settings& settings, const std::wstring& categoryName);
int connectionsFor(const Settings& settings, const std::wstring& url);
std::optional<SiteLogin> loginFor(const Settings& settings, const std::wstring& url);
bool isIgnoredSite(const Settings& settings, const std::wstring& url);
bool isCapturedType(const Settings& settings, const std::wstring& fileName);
bool hostMatches(const std::wstring& host, const std::wstring& pattern); // "*.a.com" matches "x.a.com"
std::wstring hostOf(const std::wstring& url);

// Lists split by spaces: "ZIP RAR 7Z".
std::vector<std::wstring> splitWords(const std::wstring& text);
std::wstring joinWords(const std::vector<std::wstring>& words);

} // namespace dl

#endif // DOWNLOADER_CORE_SETTINGS_H
