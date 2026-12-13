#include "Settings.h"

#include <algorithm>
#include <array>
#include <functional>
#include <sstream>

#include "Http.h"
#include "Localization.h"
#include "PartFile.h"
#include "Paths.h"
#include "Secrets.h"
#include "StateFile.h"
#include "Text.h"

namespace dl {

namespace {

constexpr wchar_t FIELD_SEPARATOR = L'|';
constexpr wchar_t WILDCARD = L'*';
constexpr std::wstring_view TRUE_TEXT = L"1";
constexpr std::wstring_view SCHEME_SEPARATOR = L"://";

// Factory defaults.
constexpr std::wstring_view DEFAULT_CAPTURE_TYPES =
    L"3GP 7Z AAC ACE AIF APK ARJ ASF AVI BIN BZ2 EXE GZ GZIP IMG ISO LZH M4A M4V MKV MOV MP3 MP4 MPA MPE MPEG "
    L"MPG MSI MSU OGG OGV PDF PLJ PPS PPT QT R0* R1* RA RAR RM RMVB SEA SIT SITX TAR TIF TIFF WAV WMA WMV Z ZIP";
constexpr std::wstring_view DEFAULT_IGNORED_SITES =
    L"*.update.microsoft.com download.windowsupdate.com *.download.windowsupdate.com siteseal.thawte.com "
    L"ecom.cimetz.com *.voice2page.com play-utx.playmycnvs.com";

// Name and folder come in the app language the first time the settings are created.
struct DefaultCategory
{
    std::string_view nameKey;
    std::wstring_view extensions;
};

constexpr std::array<DefaultCategory, 5> DEFAULT_CATEGORIES = {{
    {.nameKey = "category.compressed", .extensions = L"zip rar r0* r1* arj gz sit sitx sea ace bz2 7z tar tgz xz"},
    {.nameKey = "category.documents", .extensions = L"doc docx pdf ppt pptx pps xls xlsx odt ods odp txt rtf epub"},
    {.nameKey = "category.music", .extensions = L"mp3 wav wma mpa ram ra aac aif m4a flac ogg opus"},
    {.nameKey = "category.programs", .extensions = L"exe msi msu msix appx apk"},
    {.nameKey = "category.video",
     .extensions = L"avi mpg mpe mpeg asf wmv mov qt rm rmvb mp4 flv m4v webm ogv mkv ts 3gp"},
}};

using Reader = std::function<void(Settings&, const std::wstring&)>;
using Writer = std::function<std::wstring(const Settings&)>;

struct Field
{
    std::wstring_view key;
    Reader read;
    Writer write;
};

std::wstring boolText(bool value)
{
    if (value) {
        return L"1";
    }

    return L"0";
}

int toInt(const std::wstring& value, int fallback)
{
    return static_cast<int>(parseUnsigned(value).value_or(static_cast<uint64_t>(fallback)));
}

template <typename Enum, size_t Count>
std::wstring enumText(Enum value, const std::array<std::pair<Enum, std::wstring_view>, Count>& names)
{
    for (const auto& [item, name] : names) {
        if (item == value) {
            return std::wstring(name);
        }
    }

    return std::wstring(names.front().second);
}

template <typename Enum, size_t Count>
Enum enumFrom(const std::wstring& text, const std::array<std::pair<Enum, std::wstring_view>, Count>& names)
{
    for (const auto& [item, name] : names) {
        if (name == text) {
            return item;
        }
    }

    return names.front().first;
}

constexpr std::array<std::pair<DuplicatePolicy, std::wstring_view>, 4> DUPLICATE_NAMES = {{
    {DuplicatePolicy::Ask, L"ask"},
    {DuplicatePolicy::Rename, L"rename"},
    {DuplicatePolicy::Overwrite, L"overwrite"},
    {DuplicatePolicy::ShowExisting, L"show-existing"},
}};

constexpr std::array<std::pair<AppTheme, std::wstring_view>, 3> THEME_NAMES = {{
    {AppTheme::System, L"system"},
    {AppTheme::Light, L"light"},
    {AppTheme::Dark, L"dark"},
}};

constexpr std::array<std::pair<ProxyMode, std::wstring_view>, 4> PROXY_NAMES = {{
    {ProxyMode::System, L"system"},
    {ProxyMode::None, L"none"},
    {ProxyMode::Http, L"http"},
    {ProxyMode::Socks, L"socks"},
}};

Field boolField(std::wstring_view key, bool Settings::* member)
{
    return {.key = key,
            .read = [member](Settings& s, const std::wstring& v) { s.*member = v == TRUE_TEXT; },
            .write = [member](const Settings& s) { return boolText(s.*member); }};
}

Field intField(std::wstring_view key, int Settings::* member)
{
    return {.key = key,
            .read = [member](Settings& s, const std::wstring& v) { s.*member = toInt(v, s.*member); },
            .write = [member](const Settings& s) { return std::to_wstring(s.*member); }};
}

Field bytesField(std::wstring_view key, uint64_t Settings::* member)
{
    return {.key = key,
            .read = [member](Settings& s, const std::wstring& v) { s.*member = parseUnsigned(v).value_or(s.*member); },
            .write = [member](const Settings& s) { return std::to_wstring(s.*member); }};
}

Field textField(std::wstring_view key, std::wstring Settings::* member)
{
    return {.key = key,
            .read = [member](Settings& s, const std::wstring& v) { s.*member = v; },
            .write = [member](const Settings& s) { return s.*member; }};
}

Field wordsField(std::wstring_view key, std::vector<std::wstring> Settings::* member)
{
    return {.key = key,
            .read = [member](Settings& s, const std::wstring& v) { s.*member = splitWords(v); },
            .write = [member](const Settings& s) { return joinWords(s.*member); }};
}

const std::vector<Field>& scalarFields()
{
    static const std::vector<Field> fields = {
        boolField(L"start-with-windows", &Settings::startWithWindows),
        boolField(L"watch-clipboard", &Settings::watchClipboard),
        boolField(L"check-updates", &Settings::checkUpdates),
        {.key = L"language",
         .read = [](Settings& s, const std::wstring& v) { s.language = v; },
         .write = [](const Settings& s) { return s.language; }},
        intField(L"prevent-keys", &Settings::preventCaptureKeys),
        intField(L"force-keys", &Settings::forceCaptureKeys),
        boolField(L"capture-context-menu", &Settings::captureContextMenu),
        wordsField(L"capture-types", &Settings::captureExtensions),
        wordsField(L"ignored-sites", &Settings::ignoredSites),
        wordsField(L"browser-links", &Settings::browserLinks),
        textField(L"directory", &Settings::defaultDirectory),
        textField(L"temp-directory", &Settings::tempDirectory),
        boolField(L"server-time", &Settings::useServerTime),
        boolField(L"completed-window", &Settings::showCompletedWindow),
        boolField(L"progress-window", &Settings::showProgressWindow),
        {.key = L"duplicates",
         .read = [](Settings& s, const std::wstring& v) { s.duplicates = enumFrom(v, DUPLICATE_NAMES); },
         .write = [](const Settings& s) { return enumText(s.duplicates, DUPLICATE_NAMES); }},
        textField(L"user-agent", &Settings::manualUserAgent),
        textField(L"ffmpeg-path", &Settings::ffmpegPath),
        textField(L"ytdlp-path", &Settings::ytDlpPath),
        intField(L"retry-attempts", &Settings::retryAttempts),
        intField(L"retry-seconds", &Settings::retrySeconds),
        intField(L"max-concurrent", &Settings::maxConcurrent),
        bytesField(L"speed-limit", &Settings::speedLimitBytes),
        intField(L"connections", &Settings::connectionsPerDownload),
        boolField(L"quota", &Settings::quotaEnabled),
        bytesField(L"quota-megabytes", &Settings::quotaMegabytes),
        intField(L"quota-hours", &Settings::quotaHours),
        boolField(L"sounds", &Settings::playSounds),
        textField(L"completed-sound", &Settings::completedSound),
        textField(L"failed-sound", &Settings::failedSound),
        {.key = L"theme",
         .read = [](Settings& s, const std::wstring& v) { s.theme = enumFrom(v, THEME_NAMES); },
         .write = [](const Settings& s) { return enumText(s.theme, THEME_NAMES); }},
        boolField(L"acrylic", &Settings::acrylicEnabled),
        intField(L"background-opacity", &Settings::backgroundOpacity),
        boolField(L"glass-when-inactive", &Settings::glassWhenInactive),
        {.key = L"proxy",
         .read = [](Settings& s, const std::wstring& v) { s.proxyMode = enumFrom(v, PROXY_NAMES); },
         .write = [](const Settings& s) { return enumText(s.proxyMode, PROXY_NAMES); }},
        textField(L"proxy-host", &Settings::proxyHost),
        intField(L"proxy-port", &Settings::proxyPort),
    };

    return fields;
}

std::vector<std::wstring> splitFields(const std::wstring& text)
{
    std::vector<std::wstring> parts;
    std::wstringstream stream(text);
    std::wstring part;

    while (std::getline(stream, part, FIELD_SEPARATOR)) {
        parts.push_back(part);
    }

    return parts;
}

std::wstring joinFields(const std::vector<std::wstring>& parts)
{
    std::wstring text;

    for (const std::wstring& part : parts) {
        if (&part != &parts.front()) {
            text += FIELD_SEPARATOR;
        }

        text += part;
    }

    return text;
}

// Repeated lists: category, server and login are one line each, with fields split by '|'.
void readCategory(Settings& settings, const std::wstring& value)
{
    const std::vector<std::wstring> parts = splitFields(value);
    constexpr size_t CATEGORY_PARTS = 3;

    if (parts.size() < CATEGORY_PARTS) {
        return;
    }

    settings.categories.push_back(
        Category{.name = parts.at(0), .extensions = splitWords(toLower(parts.at(1))), .directory = parts.at(2)});
}

void readServer(Settings& settings, const std::wstring& value)
{
    const std::vector<std::wstring> parts = splitFields(value);
    constexpr size_t SERVER_PARTS = 2;

    if (parts.size() < SERVER_PARTS) {
        return;
    }

    settings.serverConnections.push_back(
        ServerConnections{.host = toLower(parts.at(0)), .connections = toInt(parts.at(1), 1)});
}

void readLogin(Settings& settings, const std::wstring& value)
{
    const std::vector<std::wstring> parts = splitFields(value);
    constexpr size_t LOGIN_PARTS = 3;

    if (parts.size() < LOGIN_PARTS) {
        return;
    }

    settings.logins.push_back(
        SiteLogin{.site = toLower(parts.at(0)), .user = parts.at(1), .password = unprotectSecret(parts.at(2))});
}

struct ListField
{
    std::wstring_view key;
    Reader read;
    std::function<void(Settings&)> clear;
};

const std::vector<ListField>& listFields()
{
    static const std::vector<ListField> fields = {
        {.key = L"category", .read = readCategory, .clear = [](Settings& s) { s.categories.clear(); }},
        {.key = L"server", .read = readServer, .clear = [](Settings& s) { s.serverConnections.clear(); }},
        {.key = L"login", .read = readLogin, .clear = [](Settings& s) { s.logins.clear(); }},
    };

    return fields;
}

// Walks the text once; on a mismatch it goes back to the last '*' and lets it take one more
// character. No recursion, so a pattern with many '*' cannot blow up the time or the stack.
bool wildcardMatch(std::wstring_view text, std::wstring_view pattern)
{
    size_t textIndex = 0;
    size_t patternIndex = 0;
    size_t starIndex = std::wstring_view::npos;
    size_t starTextIndex = 0;

    while (textIndex < text.size()) {
        const bool hasPattern = patternIndex < pattern.size();

        if (hasPattern && pattern.at(patternIndex) == WILDCARD) {
            starIndex = patternIndex;
            starTextIndex = textIndex;
            ++patternIndex;
            continue;
        }

        if (hasPattern && pattern.at(patternIndex) == text.at(textIndex)) {
            ++patternIndex;
            ++textIndex;
            continue;
        }

        if (starIndex == std::wstring_view::npos) {
            return false;
        }

        patternIndex = starIndex + 1;
        ++starTextIndex;
        textIndex = starTextIndex;
    }

    while (patternIndex < pattern.size() && pattern.at(patternIndex) == WILDCARD) {
        ++patternIndex;
    }

    return patternIndex == pattern.size();
}

std::wstring pathOf(const std::wstring& url)
{
    const size_t schemeEnd = url.find(SCHEME_SEPARATOR);
    size_t hostStart = 0;

    if (schemeEnd != std::wstring::npos) {
        hostStart = schemeEnd + SCHEME_SEPARATOR.size();
    }

    const size_t pathStart = url.find(L'/', hostStart);

    if (pathStart == std::wstring::npos) {
        return L"/";
    }

    return toLower(url.substr(pathStart));
}

bool siteMatches(const std::wstring& url, const std::wstring& site)
{
    const size_t slash = site.find(L'/');

    if (slash == std::wstring::npos) {
        return hostMatches(hostOf(url), site);
    }

    return hostMatches(hostOf(url), site.substr(0, slash)) && startsWith(pathOf(url), site.substr(slash));
}

} // namespace

Settings defaultSettings()
{
    Settings settings;
    settings.defaultDirectory = defaultDownloadsDirectory();
    settings.captureExtensions = splitWords(std::wstring(DEFAULT_CAPTURE_TYPES));
    settings.ignoredSites = splitWords(std::wstring(DEFAULT_IGNORED_SITES));
    settings.manualUserAgent = std::wstring(DEFAULT_USER_AGENT);

    for (const DefaultCategory& category : DEFAULT_CATEGORIES) {
        const std::wstring name = tr(category.nameKey);

        settings.categories.push_back(Category{.name = name,
                                               .extensions = splitWords(std::wstring(category.extensions)),
                                               .directory = joinPath(settings.defaultDirectory, name)});
    }

    return settings;
}

Settings loadSettings(const std::wstring& path)
{
    Settings settings = defaultSettings();
    const std::optional<KeyValueLines> lines = readKeyValueFile(path);

    if (!lines) {
        return settings;
    }

    std::vector<std::wstring_view> clearedLists;

    for (const auto& [key, value] : *lines) {
        const auto scalar = std::find_if(scalarFields().begin(), scalarFields().end(),
                                         [&key](const Field& field) { return field.key == key; });

        if (scalar != scalarFields().end()) {
            scalar->read(settings, value);
            continue;
        }

        const auto list = std::find_if(listFields().begin(), listFields().end(),
                                       [&key](const ListField& field) { return field.key == key; });

        if (list == listFields().end()) {
            continue;
        }

        // The first line of a list replaces the defaults.
        if (std::ranges::find(clearedLists, list->key) == clearedLists.end()) {
            list->clear(settings);
            clearedLists.push_back(list->key);
        }

        list->read(settings, value);
    }

    return settings;
}

bool saveSettings(const std::wstring& path, const Settings& settings)
{
    KeyValueLines lines;

    for (const Field& field : scalarFields()) {
        lines.emplace_back(std::wstring(field.key), field.write(settings));
    }

    for (const Category& category : settings.categories) {
        lines.emplace_back(L"category",
                           joinFields({category.name, joinWords(category.extensions), category.directory}));
    }

    for (const ServerConnections& server : settings.serverConnections) {
        lines.emplace_back(L"server", joinFields({server.host, std::to_wstring(server.connections)}));
    }

    for (const SiteLogin& login : settings.logins) {
        lines.emplace_back(L"login", joinFields({login.site, login.user, protectSecret(login.password)}));
    }

    return writeKeyValueFile(path, lines);
}

std::wstring extensionOf(const std::wstring& fileName)
{
    const size_t dot = fileName.rfind(L'.');

    if (dot == std::wstring::npos || dot + 1 >= fileName.size()) {
        return {};
    }

    return toLower(fileName.substr(dot + 1));
}

std::optional<Category> categoryFor(const Settings& settings, const std::wstring& fileName)
{
    const std::wstring extension = extensionOf(fileName);

    if (extension.empty()) {
        return std::nullopt;
    }

    for (const Category& category : settings.categories) {
        const auto matches = [&extension](const std::wstring& pattern) {
            return wildcardMatch(extension, pattern);
        };

        if (std::ranges::any_of(category.extensions, matches)) {
            return category;
        }
    }

    return std::nullopt;
}

std::optional<Category> categoryNamed(const Settings& settings, const std::wstring& name)
{
    const auto found =
        std::ranges::find_if(settings.categories, [&name](const Category& category) { return category.name == name; });

    if (found == settings.categories.end()) {
        return std::nullopt;
    }

    return *found;
}

std::wstring directoryFor(const Settings& settings, const std::wstring& categoryName)
{
    const std::optional<Category> category = categoryNamed(settings, categoryName);

    if (!category || category->directory.empty()) {
        return settings.defaultDirectory;
    }

    return category->directory;
}

int connectionsFor(const Settings& settings, const std::wstring& url)
{
    const std::wstring host = hostOf(url);

    for (const ServerConnections& server : settings.serverConnections) {
        if (hostMatches(host, server.host)) {
            return server.connections;
        }
    }

    return settings.connectionsPerDownload;
}

std::optional<SiteLogin> loginFor(const Settings& settings, const std::wstring& url)
{
    for (const SiteLogin& login : settings.logins) {
        if (siteMatches(url, login.site)) {
            return login;
        }
    }

    return std::nullopt;
}

bool isIgnoredSite(const Settings& settings, const std::wstring& url)
{
    const std::wstring host = hostOf(url);

    return std::ranges::any_of(settings.ignoredSites,
                               [&host](const std::wstring& pattern) { return hostMatches(host, pattern); });
}

bool isCapturedType(const Settings& settings, const std::wstring& fileName)
{
    const std::wstring extension = extensionOf(fileName);

    return !extension.empty() &&
           std::ranges::any_of(settings.captureExtensions, [&extension](const std::wstring& pattern) {
               return wildcardMatch(extension, toLower(pattern));
           });
}

bool hostMatches(const std::wstring& host, const std::wstring& pattern)
{
    return wildcardMatch(toLower(host), toLower(pattern));
}

std::wstring hostOf(const std::wstring& url)
{
    const size_t schemeEnd = url.find(SCHEME_SEPARATOR);
    size_t start = 0;

    if (schemeEnd != std::wstring::npos) {
        start = schemeEnd + SCHEME_SEPARATOR.size();
    }

    const size_t end = url.find_first_of(L"/:?#", start);

    if (end == std::wstring::npos) {
        return toLower(url.substr(start));
    }

    return toLower(url.substr(start, end - start));
}

std::vector<std::wstring> splitWords(const std::wstring& text)
{
    std::vector<std::wstring> words;
    std::wstringstream stream(text);
    std::wstring word;

    while (stream >> word) {
        words.push_back(word);
    }

    return words;
}

std::wstring joinWords(const std::vector<std::wstring>& words)
{
    std::wstring text;

    for (const std::wstring& word : words) {
        if (!text.empty()) {
            text += L' ';
        }

        text += word;
    }

    return text;
}

} // namespace dl
