#include "pch.h"

#include "ExternalRequest.h"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

#include "Media.h"
#include "Text.h"

namespace Downloader {

namespace {

using winrt::Windows::Data::Json::JsonObject;

constexpr std::wstring_view ACTION_ADD = L"add";
constexpr std::wstring_view ACTION_SHOW = L"show";
constexpr std::wstring_view ACTION_TRAY = L"tray";
constexpr size_t MAX_TITLE_LENGTH = 150;
constexpr std::wstring_view VIDEO_EXTENSION = L".mp4";

struct HeaderField
{
    std::wstring_view jsonKey;
    std::wstring_view headerName;
};

// JSON fields that become HTTP headers, so the server treats us like the browser.
constexpr std::array<HeaderField, 3> HEADER_FIELDS = {{
    {.jsonKey = L"referrer", .headerName = L"Referer"},
    {.jsonKey = L"cookies", .headerName = L"Cookie"},
    {.jsonKey = L"userAgent", .headerName = L"User-Agent"},
}};

std::wstring stringField(const JsonObject& object, std::wstring_view key)
{
    return std::wstring(object.GetNamedString(winrt::hstring(key), L""));
}

std::vector<std::wstring> commandLineArguments()
{
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);

    if (arguments == nullptr) {
        return {};
    }

    // The first argument is the program itself.
    const std::span<LPWSTR> all(arguments, static_cast<size_t>(count));
    std::vector<std::wstring> result;

    if (count > 1) {
        result.assign(all.begin() + 1, all.end());
    }

    LocalFree(static_cast<HLOCAL>(arguments));

    return result;
}

std::wstring firstUrlArgument()
{
    const std::vector<std::wstring> arguments = commandLineArguments();
    const auto url = std::ranges::find_if(arguments, isWebUrl);

    if (url == arguments.end()) {
        return {};
    }

    return *url;
}

void setString(JsonObject& object, std::wstring_view key, std::wstring_view value)
{
    object.SetNamedValue(winrt::hstring(key), winrt::Windows::Data::Json::JsonValue::CreateStringValue(value));
}

// A video has no file name in its link: the page title names it.
std::wstring videoFileName(const std::wstring& title)
{
    std::wstring name = dl::trim(dl::sanitizeFileName(dl::trim(title)));

    if (name.size() > MAX_TITLE_LENGTH) {
        name.resize(MAX_TITLE_LENGTH);
    }

    if (name.empty()) {
        return std::wstring(dl::DEFAULT_VIDEO_NAME);
    }

    return name + std::wstring(VIDEO_EXTENSION);
}

} // namespace

bool isWebUrl(const std::wstring& text)
{
    const std::wstring lower = dl::toLower(dl::trim(text));
    return dl::startsWith(lower, L"http://") || dl::startsWith(lower, L"https://");
}

bool hasArgument(std::wstring_view argument)
{
    const std::vector<std::wstring> arguments = commandLineArguments();
    return std::ranges::find(arguments, argument) != arguments.end();
}

bool startsInTray()
{
    return hasArgument(TRAY_ARGUMENT);
}

std::string commandLineRequest()
{
    JsonObject request;
    const std::wstring url = firstUrlArgument();
    setString(request, L"action", ACTION_SHOW);

    if (startsInTray()) {
        setString(request, L"action", ACTION_TRAY);
    }

    if (!url.empty()) {
        setString(request, L"action", ACTION_ADD);
        setString(request, L"url", url);
    }

    return dl::toUtf8(request.Stringify());
}

std::optional<ExternalRequest> parseExternalRequest(const std::string& message)
{
    JsonObject object{nullptr};

    if (!JsonObject::TryParse(winrt::hstring(dl::fromUtf8(message)), object)) {
        return std::nullopt;
    }

    ExternalRequest request;
    const std::wstring action = stringField(object, L"action");
    request.showWindow = action == ACTION_SHOW;

    if (action != ACTION_ADD) {
        return request;
    }

    const std::wstring url = dl::trim(stringField(object, L"url"));

    if (!isWebUrl(url)) {
        return std::nullopt;
    }

    dl::NewDownload download;
    download.url = url;
    download.link = dl::trim(stringField(object, L"link"));
    download.fileName = stringField(object, L"fileName");
    download.media = dl::mediaFromKey(stringField(object, L"media")).value_or(dl::MediaKind::File);

    if (download.media != dl::MediaKind::File && download.fileName.empty()) {
        download.fileName = videoFileName(stringField(object, L"title"));
    }

    for (const HeaderField& field : HEADER_FIELDS) {
        const std::wstring value = stringField(object, field.jsonKey);

        if (!value.empty()) {
            download.headers.push_back(std::wstring(field.headerName) + L": " + value);
        }
    }

    // Only the extension sends the User-Agent: it is the sign that the request came from the browser.
    download.fromBrowser = !stringField(object, L"userAgent").empty();
    request.download = download;

    return request;
}

} // namespace Downloader
