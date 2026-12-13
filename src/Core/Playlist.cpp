#include "Playlist.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <ranges>
#include <span>
#include <utility>

#include <windows.h>

#include <shlwapi.h>
#include <wrl/client.h>
#include <xmllite.h>

#include "Text.h"

#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "xmllite.lib")

namespace dl {

namespace {

// Bounds for text that comes from the web.
constexpr size_t MAX_TEXT_BYTES = 64ULL * 1024 * 1024;
constexpr size_t MAX_LINE_LENGTH = 64ULL * 1024;
constexpr size_t MAX_PIECES = 200000;
constexpr size_t MAX_CHOICES = 1000; // variants or audio renditions
constexpr size_t MAX_ATTRIBUTES = 128;
constexpr size_t MAX_XML_NODES = 500000;
constexpr size_t MAX_XML_TEXT = 8192;
constexpr LONG_PTR MAX_XML_DEPTH = 64;
constexpr size_t MAX_TEMPLATE_WIDTH = 32;
constexpr int MAX_PICTURE_SIDE = 100000;
constexpr double MAX_DURATION_SECONDS = 1e9;
constexpr double COUNT_TOLERANCE = 1e-6; // so 10 s / 2 s gives 5 pieces even with rounding noise

constexpr size_t HEX_DIGITS_PER_BYTE = 2;
constexpr unsigned BITS_PER_HEX_DIGIT = 4;
constexpr int HEX_LETTER_OFFSET = 10;
constexpr int INVALID_HEX = -1;
constexpr double BITS_PER_MEGABIT = 1e6;
constexpr uint64_t BITS_PER_KILOBIT = 1000;

constexpr std::string_view SPACES = " \t\r\n";
constexpr std::string_view UTF8_BOM = "\xEF\xBB\xBF";

// HLS tags (RFC 8216).
constexpr std::string_view HLS_HEADER = "#EXTM3U";
constexpr std::string_view TAG_STREAM_INF = "#EXT-X-STREAM-INF:";
constexpr std::string_view TAG_MEDIA = "#EXT-X-MEDIA:";
constexpr std::string_view TAG_KEY = "#EXT-X-KEY:";
constexpr std::string_view TAG_SESSION_KEY = "#EXT-X-SESSION-KEY:";
constexpr std::string_view TAG_EXTINF = "#EXTINF:";
constexpr std::string_view TAG_BYTERANGE = "#EXT-X-BYTERANGE:";
constexpr std::string_view TAG_MAP = "#EXT-X-MAP:";
constexpr std::string_view TAG_MEDIA_SEQUENCE = "#EXT-X-MEDIA-SEQUENCE:";
constexpr std::string_view TAG_PLAYLIST_TYPE = "#EXT-X-PLAYLIST-TYPE:";
constexpr std::string_view TAG_ENDLIST = "#EXT-X-ENDLIST";
constexpr std::string_view METHOD_NONE = "NONE";
constexpr std::string_view METHOD_AES_128 = "AES-128";
constexpr std::string_view KEY_FORMAT_IDENTITY = "identity";
constexpr std::string_view PLAYLIST_TYPE_VOD = "VOD";

constexpr std::array<std::pair<std::wstring_view, StreamKind>, 6> CONTENT_TYPES = {{
    {L"application/vnd.apple.mpegurl", StreamKind::Hls},
    {L"application/x-mpegurl", StreamKind::Hls},
    {L"audio/mpegurl", StreamKind::Hls},
    {L"audio/x-mpegurl", StreamKind::Hls},
    {L"application/dash+xml", StreamKind::Dash},
    {L"video/vnd.mpeg.dash.mpd", StreamKind::Dash},
}};

constexpr std::array<std::wstring_view, 6> MP4_EXTENSIONS = {L".m4s", L".mp4", L".m4a", L".m4v", L".cmfv", L".cmfa"};

// URL pieces (RFC 3986 section 5.2.4).
constexpr std::wstring_view PARENT_PREFIX = L"../";
constexpr std::wstring_view CURRENT_PREFIX = L"./";
constexpr std::wstring_view CURRENT_IN_PATH = L"/./";
constexpr std::wstring_view CURRENT_AT_END = L"/.";
constexpr std::wstring_view PARENT_IN_PATH = L"/../";
constexpr std::wstring_view PARENT_AT_END = L"/..";
constexpr std::wstring_view ROOT_PATH = L"/";

// ---------------------------------------------------------------- text

std::string_view trimView(std::string_view text)
{
    const size_t first = text.find_first_not_of(SPACES);

    if (first == std::string_view::npos) {
        return {};
    }

    const size_t last = text.find_last_not_of(SPACES);

    return text.substr(first, last - first + 1);
}

std::string_view withoutBom(std::string_view text)
{
    if (text.starts_with(UTF8_BOM)) {
        return text.substr(UTF8_BOM.size());
    }

    return text;
}

// Calls `visit` with each trimmed line; CRLF and LF both work, oversized lines are skipped.
template <typename Visit>
void forEachLine(std::string_view text, const Visit& visit)
{
    std::string_view rest = text;

    while (!rest.empty()) {
        const size_t end = std::min(rest.find('\n'), rest.size());
        const std::string_view line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));

        if (line.size() <= MAX_LINE_LENGTH) {
            visit(trimView(line));
        }
    }
}

// Text after "TAG" when the line starts with it.
std::optional<std::string_view> tagValue(std::string_view line, std::string_view tag)
{
    if (!line.starts_with(tag)) {
        return std::nullopt;
    }

    return line.substr(tag.size());
}

std::optional<uint64_t> toUnsigned(std::string_view text)
{
    if (text.empty()) {
        return std::nullopt;
    }

    uint64_t value = 0;
    const auto [end, error] = std::from_chars(std::to_address(text.begin()), std::to_address(text.end()), value);

    if (error != std::errc{} || end != std::to_address(text.end())) {
        return std::nullopt;
    }

    return value;
}

std::optional<double> toDouble(std::string_view text)
{
    if (text.empty()) {
        return std::nullopt;
    }

    double value = 0;
    const auto [end, error] = std::from_chars(std::to_address(text.begin()), std::to_address(text.end()), value);

    if (error != std::errc{} || end != std::to_address(text.end()) || !std::isfinite(value) || value < 0 ||
        value > MAX_DURATION_SECONDS) {
        return std::nullopt;
    }

    return value;
}

// Numbers in XML attributes are ASCII; anything else is not a number.
std::string asciiOf(std::wstring_view text)
{
    std::string ascii;
    ascii.reserve(text.size());

    for (const wchar_t c : text) {
        if (c > 0x7F) {
            return {};
        }

        ascii.push_back(static_cast<char>(c));
    }

    return ascii;
}

std::optional<double> toDouble(std::wstring_view text)
{
    return toDouble(std::string_view(asciiOf(trim(text))));
}

int hexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }

    if (c >= 'a' && c <= 'f') {
        return c - 'a' + HEX_LETTER_OFFSET;
    }

    if (c >= 'A' && c <= 'F') {
        return c - 'A' + HEX_LETTER_OFFSET;
    }

    return INVALID_HEX;
}

bool isAsciiLetter(wchar_t c)
{
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
}

bool isSchemeChar(wchar_t c)
{
    return isAsciiLetter(c) || (c >= L'0' && c <= L'9') || c == L'+' || c == L'-' || c == L'.';
}

bool isScheme(std::wstring_view text)
{
    return !text.empty() && isAsciiLetter(text.front()) && std::ranges::all_of(text, isSchemeChar);
}

// ---------------------------------------------------------------- URLs

struct UrlParts
{
    std::wstring_view scheme;
    std::optional<std::wstring_view> authority;
    std::wstring_view path;
    std::optional<std::wstring_view> query;
    std::optional<std::wstring_view> fragment;
};

// Cuts "?x" or "#x" off the end of `rest`.
std::optional<std::wstring_view> cutSuffix(std::wstring_view& rest, wchar_t marker)
{
    const size_t position = rest.find(marker);

    if (position == std::wstring_view::npos) {
        return std::nullopt;
    }

    const std::wstring_view suffix = rest.substr(position + 1);
    rest = rest.substr(0, position);

    return suffix;
}

UrlParts splitUrl(std::wstring_view url)
{
    UrlParts parts;
    const size_t colon = url.find_first_of(L":/?#");

    if (colon != std::wstring_view::npos && url.at(colon) == L':' && isScheme(url.substr(0, colon))) {
        parts.scheme = url.substr(0, colon);
        url.remove_prefix(colon + 1);
    }

    if (url.starts_with(L"//")) {
        url.remove_prefix(2);
        const size_t end = std::min(url.find_first_of(L"/?#"), url.size());
        parts.authority = url.substr(0, end);
        url.remove_prefix(end);
    }

    parts.fragment = cutSuffix(url, L'#');
    parts.query = cutSuffix(url, L'?');
    parts.path = url;

    return parts;
}

void dropLastSegment(std::wstring& output)
{
    const size_t slash = output.rfind(L'/');

    if (slash == std::wstring::npos) {
        output.clear();
        return;
    }

    output.erase(slash);
}

// One step of remove_dot_segments; returns what is left of the input.
std::wstring_view removeOneDotStep(std::wstring_view input, std::wstring& output)
{
    if (input.starts_with(PARENT_PREFIX)) {
        return input.substr(PARENT_PREFIX.size());
    }

    if (input.starts_with(CURRENT_PREFIX)) {
        return input.substr(CURRENT_PREFIX.size());
    }

    if (input.starts_with(CURRENT_IN_PATH)) {
        return input.substr(CURRENT_IN_PATH.size() - 1);
    }

    if (input == CURRENT_AT_END) {
        return ROOT_PATH;
    }

    if (input.starts_with(PARENT_IN_PATH)) {
        dropLastSegment(output);
        return input.substr(PARENT_IN_PATH.size() - 1);
    }

    if (input == PARENT_AT_END) {
        dropLastSegment(output);
        return ROOT_PATH;
    }

    if (input == L"." || input == L"..") {
        return {};
    }

    const size_t length = std::min(input.find(L'/', 1), input.size());
    output.append(input.substr(0, length));

    return input.substr(length);
}

std::wstring removeDotSegments(std::wstring_view path)
{
    std::wstring output;

    while (!path.empty()) {
        path = removeOneDotStep(path, output);
    }

    return output;
}

std::wstring mergePaths(const UrlParts& base, std::wstring_view relative)
{
    if (base.authority && base.path.empty()) {
        return std::wstring(ROOT_PATH) + std::wstring(relative);
    }

    const size_t slash = base.path.rfind(L'/');

    if (slash == std::wstring_view::npos) {
        return std::wstring(relative);
    }

    return std::wstring(base.path.substr(0, slash + 1)) + std::wstring(relative);
}

std::wstring composeUrl(const UrlParts& parts, std::wstring_view path)
{
    std::wstring url(parts.scheme);
    url += L':';

    if (parts.authority) {
        url += L"//";
        url += *parts.authority;
    }

    url += path;

    if (parts.query) {
        url += L'?';
        url += *parts.query;
    }

    if (parts.fragment) {
        url += L'#';
        url += *parts.fragment;
    }

    return url;
}

// RFC 3986 section 5.2.2. Text.h's resolveUrl is enough for redirects but keeps "../" as is,
// and playlists use it a lot.
std::wstring resolveReference(std::wstring_view base, std::wstring_view reference)
{
    const UrlParts relative = splitUrl(reference);

    if (!relative.scheme.empty()) {
        return composeUrl(relative, removeDotSegments(relative.path));
    }

    const UrlParts origin = splitUrl(base);

    if (origin.scheme.empty()) {
        return std::wstring(reference);
    }

    UrlParts target = relative;
    target.scheme = origin.scheme;

    if (relative.authority) {
        return composeUrl(target, removeDotSegments(relative.path));
    }

    target.authority = origin.authority;

    if (relative.path.empty()) {
        if (!relative.query) {
            target.query = origin.query;
        }

        return composeUrl(target, origin.path);
    }

    if (relative.path.starts_with(L'/')) {
        return composeUrl(target, removeDotSegments(relative.path));
    }

    return composeUrl(target, removeDotSegments(mergePaths(origin, relative.path)));
}

std::wstring lowerPathOf(std::wstring_view url)
{
    return toLower(splitUrl(url).path);
}

bool hasMp4Extension(std::wstring_view url)
{
    const std::wstring path = lowerPathOf(url);

    return std::ranges::any_of(MP4_EXTENSIONS,
                               [&path](std::wstring_view extension) { return path.ends_with(extension); });
}

// ---------------------------------------------------------------- HLS attribute lists

struct Attribute
{
    std::string_view name;
    std::string_view value;
};

using AttributeList = std::vector<Attribute>;

struct ValueSpan
{
    std::string_view text;
    size_t next = 0;
};

size_t afterComma(size_t comma, size_t size)
{
    if (comma == std::string_view::npos) {
        return size;
    }

    return comma + 1;
}

// A value at `start`: "quoted, with commas" or plain up to the next comma.
ValueSpan attributeValueAt(std::string_view text, size_t start)
{
    if (start < text.size() && text.at(start) == '"') {
        const size_t closing = text.find('"', start + 1);

        if (closing == std::string_view::npos) {
            return ValueSpan{.text = text.substr(start + 1), .next = text.size()};
        }

        return ValueSpan{.text = text.substr(start + 1, closing - start - 1),
                         .next = afterComma(text.find(',', closing), text.size())};
    }

    const size_t comma = text.find(',', start);

    return ValueSpan{.text = trimView(text.substr(start, comma - start)), .next = afterComma(comma, text.size())};
}

AttributeList parseAttributes(std::string_view text)
{
    AttributeList list;
    size_t position = 0;

    while (position < text.size() && list.size() < MAX_ATTRIBUTES) {
        const size_t equals = text.find('=', position);

        if (equals == std::string_view::npos) {
            return list;
        }

        const ValueSpan value = attributeValueAt(text, equals + 1);
        list.push_back(Attribute{.name = trimView(text.substr(position, equals - position)), .value = value.text});
        position = value.next;
    }

    return list;
}

std::string_view attributeOf(const AttributeList& list, std::string_view name)
{
    const auto found = std::ranges::find(list, name, &Attribute::name);

    if (found == list.end()) {
        return {};
    }

    return found->value;
}

std::wstring wideAttribute(const AttributeList& list, std::string_view name)
{
    return fromUtf8(attributeOf(list, name));
}

// "n@o": n bytes from o. Without "@o" the range continues where the previous one ended.
std::optional<ByteRange> parseByteRange(std::string_view text, uint64_t defaultStart)
{
    const size_t at = text.find('@');
    const std::optional<uint64_t> length = toUnsigned(text.substr(0, at));

    if (!length || *length == 0) {
        return std::nullopt;
    }

    uint64_t start = defaultStart;

    if (at != std::string_view::npos) {
        const std::optional<uint64_t> offset = toUnsigned(text.substr(at + 1));

        if (!offset) {
            return std::nullopt;
        }

        start = *offset;
    }

    if (start > std::numeric_limits<uint64_t>::max() - (*length - 1)) {
        return std::nullopt;
    }

    return ByteRange{.first = start, .last = start + *length - 1};
}

// "0x0123..." -> 16 bytes, right-aligned like a big number.
std::optional<StreamIv> parseIv(std::string_view text)
{
    if (!text.starts_with("0x") && !text.starts_with("0X")) {
        return std::nullopt;
    }

    const std::string_view digits = text.substr(2);

    if (digits.empty() || digits.size() > STREAM_IV_BYTES * HEX_DIGITS_PER_BYTE) {
        return std::nullopt;
    }

    StreamIv iv{};
    size_t nibble = 0;

    for (const char digit : std::views::reverse(digits)) {
        const int value = hexValue(digit);

        if (value == INVALID_HEX) {
            return std::nullopt;
        }

        const size_t index = STREAM_IV_BYTES - 1 - (nibble / HEX_DIGITS_PER_BYTE);
        const unsigned shift = BITS_PER_HEX_DIGIT * static_cast<unsigned>(nibble % HEX_DIGITS_PER_BYTE);
        iv.at(index) = static_cast<uint8_t>(iv.at(index) | (static_cast<unsigned>(value) << shift));
        ++nibble;
    }

    return iv;
}

// SAMPLE-AES and key formats other than "identity" need a license server: we cannot decrypt them.
bool isDrmKey(const AttributeList& attributes)
{
    const std::string_view method = attributeOf(attributes, "METHOD");

    if (method.empty() || method == METHOD_NONE) {
        return false;
    }

    if (method != METHOD_AES_128) {
        return true;
    }

    const std::string_view format = attributeOf(attributes, "KEYFORMAT");

    return !format.empty() && format != KEY_FORMAT_IDENTITY;
}

bool isBetterVariant(const StreamVariant& left, const StreamVariant& right)
{
    if (left.height != right.height) {
        return left.height > right.height;
    }

    return left.bandwidth > right.bandwidth;
}

int pictureSide(std::wstring_view text)
{
    const std::optional<uint64_t> value = parseUnsigned(text);

    if (!value || *value > static_cast<uint64_t>(MAX_PICTURE_SIDE)) {
        return 0;
    }

    return static_cast<int>(*value);
}

// ---------------------------------------------------------------- HLS master

struct Resolution
{
    int width = 0;
    int height = 0;
};

Resolution parseResolution(std::string_view text)
{
    const size_t separator = text.find_first_of("xX");

    if (separator == std::string_view::npos) {
        return {};
    }

    const std::wstring wide = fromUtf8(text);

    return Resolution{.width = pictureSide(std::wstring_view(wide).substr(0, separator)),
                      .height = pictureSide(std::wstring_view(wide).substr(separator + 1))};
}

StreamVariant variantFrom(const AttributeList& attributes)
{
    const Resolution resolution = parseResolution(attributeOf(attributes, "RESOLUTION"));

    return StreamVariant{.url = L"",
                         .id = L"",
                         .bandwidth = toUnsigned(attributeOf(attributes, "BANDWIDTH")).value_or(0),
                         .width = resolution.width,
                         .height = resolution.height,
                         .codecs = wideAttribute(attributes, "CODECS"),
                         .audioGroup = wideAttribute(attributes, "AUDIO")};
}

void addAudio(StreamInfo& info, const AttributeList& attributes, const std::wstring& baseUrl)
{
    const std::string_view uri = attributeOf(attributes, "URI");

    if (attributeOf(attributes, "TYPE") != "AUDIO" || uri.empty() || info.audios.size() >= MAX_CHOICES) {
        return;
    }

    info.audios.push_back(StreamAudio{.url = resolveReference(baseUrl, fromUtf8(uri)),
                                      .id = L"",
                                      .groupId = wideAttribute(attributes, "GROUP-ID"),
                                      .language = wideAttribute(attributes, "LANGUAGE"),
                                      .name = wideAttribute(attributes, "NAME"),
                                      .bandwidth = 0,
                                      .isDefault = attributeOf(attributes, "DEFAULT") == "YES"});
}

struct MasterState
{
    StreamInfo info;
    std::optional<StreamVariant> pending; // EXT-X-STREAM-INF waiting for its URI line
};

void readMasterLine(MasterState& state, std::string_view line, const std::wstring& baseUrl)
{
    if (const auto value = tagValue(line, TAG_STREAM_INF); value) {
        state.pending = variantFrom(parseAttributes(*value));
        return;
    }

    if (const auto value = tagValue(line, TAG_MEDIA); value) {
        addAudio(state.info, parseAttributes(*value), baseUrl);
        return;
    }

    if (const auto value = tagValue(line, TAG_SESSION_KEY); value) {
        state.info.drm = state.info.drm || isDrmKey(parseAttributes(*value));
        return;
    }

    if (line.empty() || line.starts_with('#') || !state.pending) {
        return;
    }

    if (state.info.variants.size() < MAX_CHOICES) {
        state.pending->url = resolveReference(baseUrl, fromUtf8(line));
        state.info.variants.push_back(std::move(*state.pending));
    }

    state.pending.reset();
}

// A media playlist given directly: one variant, the playlist itself.
StreamInfo mediaPlaylistInfo(std::string_view text, const std::wstring& baseUrl)
{
    StreamInfo info;
    info.variants.push_back(StreamVariant{.url = baseUrl});
    bool hasEnd = false;

    forEachLine(text, [&](std::string_view line) {
        if (const auto value = tagValue(line, TAG_KEY); value) {
            info.drm = info.drm || isDrmKey(parseAttributes(*value));
        }

        hasEnd = hasEnd || line == TAG_ENDLIST || tagValue(line, TAG_PLAYLIST_TYPE) == PLAYLIST_TYPE_VOD;
    });

    info.isLive = !hasEnd;

    return info;
}

// ---------------------------------------------------------------- HLS media

struct MediaState
{
    StreamTrack track;
    double pendingDuration = 0;
    std::optional<ByteRange> pendingRange;
    uint64_t nextRangeStart = 0;
    uint64_t sequence = 0;
    std::wstring keyUrl;
    std::optional<StreamIv> iv;
    bool isTooLong = false;
};

void applyKey(MediaState& state, const AttributeList& attributes, const std::wstring& baseUrl)
{
    const std::string_view uri = attributeOf(attributes, "URI");
    state.iv = parseIv(attributeOf(attributes, "IV"));
    state.keyUrl.clear();

    if (attributeOf(attributes, "METHOD") == METHOD_AES_128 && !uri.empty()) {
        state.keyUrl = resolveReference(baseUrl, fromUtf8(uri));
    }
}

void applyMap(MediaState& state, const AttributeList& attributes, const std::wstring& baseUrl)
{
    const std::string_view uri = attributeOf(attributes, "URI");

    if (uri.empty()) {
        return;
    }

    StreamPiece init{.url = resolveReference(baseUrl, fromUtf8(uri)),
                     .range = std::nullopt,
                     .keyUrl = state.keyUrl,
                     .iv = state.iv,
                     .sequence = state.sequence};
    const std::string_view range = attributeOf(attributes, "BYTERANGE");

    if (!range.empty()) {
        init.range = parseByteRange(range, 0);
    }

    state.track.init = std::move(init);
}

void applyByteRange(MediaState& state, std::string_view value)
{
    state.pendingRange = parseByteRange(value, state.nextRangeStart);

    if (state.pendingRange) {
        state.nextRangeStart = *state.pendingRange->last + 1;
    }
}

void addMediaPiece(MediaState& state, std::string_view line, const std::wstring& baseUrl)
{
    if (state.track.pieces.size() >= MAX_PIECES) {
        state.isTooLong = true;
        return;
    }

    state.track.pieces.push_back(StreamPiece{.url = resolveReference(baseUrl, fromUtf8(line)),
                                             .range = state.pendingRange,
                                             .keyUrl = state.keyUrl,
                                             .iv = state.iv,
                                             .sequence = state.sequence});
    state.track.durationSeconds += state.pendingDuration;
    ++state.sequence;
    state.pendingDuration = 0;
    state.pendingRange.reset();
}

// Returns true when the line was a tag this parser understands.
bool readMediaTag(MediaState& state, std::string_view line, const std::wstring& baseUrl)
{
    if (const auto value = tagValue(line, TAG_EXTINF); value) {
        state.pendingDuration = toDouble(trimView(value->substr(0, value->find(',')))).value_or(0);
        return true;
    }

    if (const auto value = tagValue(line, TAG_BYTERANGE); value) {
        applyByteRange(state, trimView(*value));
        return true;
    }

    if (const auto value = tagValue(line, TAG_KEY); value) {
        applyKey(state, parseAttributes(*value), baseUrl);
        return true;
    }

    if (const auto value = tagValue(line, TAG_MAP); value) {
        applyMap(state, parseAttributes(*value), baseUrl);
        return true;
    }

    if (const auto value = tagValue(line, TAG_MEDIA_SEQUENCE); value) {
        state.sequence = toUnsigned(trimView(*value)).value_or(0);
        return true;
    }

    return false;
}

void readMediaLine(MediaState& state, std::string_view line, const std::wstring& baseUrl)
{
    if (readMediaTag(state, line, baseUrl) || line.empty() || line.starts_with('#')) {
        return;
    }

    addMediaPiece(state, line, baseUrl);
}

// ---------------------------------------------------------------- XML (XmlLite into a small tree)

struct XmlNode
{
    std::wstring name;
    std::vector<std::pair<std::wstring, std::wstring>> attributes;
    std::wstring text;
    std::vector<size_t> children;
};

using XmlTree = std::vector<XmlNode>; // [0] is the document, its children the top elements

std::wstring readerText(IXmlReader& reader, bool wantsName)
{
    const wchar_t* text = nullptr;
    UINT length = 0;
    HRESULT result = S_OK;

    if (wantsName) {
        result = reader.GetLocalName(&text, &length);
    }

    if (!wantsName) {
        result = reader.GetValue(&text, &length);
    }

    if (FAILED(result) || text == nullptr) {
        return {};
    }

    return {text, length};
}

bool readAttributes(IXmlReader& reader, XmlNode& node)
{
    HRESULT result = reader.MoveToFirstAttribute();

    while (result == S_OK && node.attributes.size() < MAX_ATTRIBUTES) {
        node.attributes.emplace_back(readerText(reader, true), readerText(reader, false));
        result = reader.MoveToNextAttribute();
    }

    reader.MoveToElement();

    return SUCCEEDED(result);
}

bool openElement(IXmlReader& reader, XmlTree& tree, std::vector<size_t>& open)
{
    if (tree.size() >= MAX_XML_NODES) {
        return false;
    }

    const bool isEmpty = reader.IsEmptyElement() != FALSE;
    XmlNode node;
    node.name = readerText(reader, true);

    if (!readAttributes(reader, node)) {
        return false;
    }

    const size_t index = tree.size();
    tree.at(open.back()).children.push_back(index);
    tree.push_back(std::move(node));

    if (!isEmpty) {
        open.push_back(index);
    }

    return true;
}

void appendText(IXmlReader& reader, XmlNode& node)
{
    const std::wstring text = readerText(reader, false);
    const size_t room = MAX_XML_TEXT - std::min(node.text.size(), MAX_XML_TEXT);
    node.text.append(std::wstring_view(text).substr(0, room));
}

bool readNode(IXmlReader& reader, XmlNodeType type, XmlTree& tree, std::vector<size_t>& open)
{
    if (type == XmlNodeType_Element) {
        return openElement(reader, tree, open);
    }

    if (type == XmlNodeType_EndElement && open.size() > 1) {
        open.pop_back();
        return true;
    }

    if (type == XmlNodeType_Text || type == XmlNodeType_CDATA) {
        appendText(reader, tree.at(open.back()));
    }

    return true;
}

Microsoft::WRL::ComPtr<IXmlReader> createReader(std::string_view xml)
{
    const std::vector<BYTE> bytes(xml.begin(), xml.end());
    Microsoft::WRL::ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size())));
    Microsoft::WRL::ComPtr<IXmlReader> reader;

    if (stream == nullptr || FAILED(CreateXmlReader(IID_PPV_ARGS(reader.GetAddressOf()), nullptr))) {
        return nullptr;
    }

    // No DTD: entity expansion is the classic way to blow up an XML parser.
    const bool isReady = SUCCEEDED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) &&
                         SUCCEEDED(reader->SetProperty(XmlReaderProperty_MaxElementDepth, MAX_XML_DEPTH)) &&
                         SUCCEEDED(reader->SetInput(stream.Get()));

    if (!isReady) {
        return nullptr;
    }

    return reader;
}

// Empty when the XML is malformed or too big.
XmlTree parseXml(std::string_view xml)
{
    if (xml.empty() || xml.size() > MAX_TEXT_BYTES) {
        return {};
    }

    const Microsoft::WRL::ComPtr<IXmlReader> reader = createReader(xml);

    if (reader == nullptr) {
        return {};
    }

    XmlTree tree(1);
    std::vector<size_t> open{0};
    XmlNodeType type = XmlNodeType_None;
    HRESULT result = reader->Read(&type);

    while (result == S_OK) {
        if (!readNode(*reader.Get(), type, tree, open)) {
            return {};
        }

        result = reader->Read(&type);
    }

    if (FAILED(result)) {
        return {};
    }

    return tree;
}

std::vector<size_t> childrenNamed(const XmlTree& tree, size_t parent, std::wstring_view name)
{
    std::vector<size_t> found;

    for (const size_t child : tree.at(parent).children) {
        if (tree.at(child).name == name) {
            found.push_back(child);
        }
    }

    return found;
}

std::optional<size_t> firstChild(const XmlTree& tree, size_t parent, std::wstring_view name)
{
    const std::vector<size_t>& children = tree.at(parent).children;
    const auto found = std::ranges::find_if(children, [&](size_t child) { return tree.at(child).name == name; });

    if (found == children.end()) {
        return std::nullopt;
    }

    return *found;
}

std::wstring_view xmlAttribute(const XmlTree& tree, size_t node, std::wstring_view name)
{
    const auto& attributes = tree.at(node).attributes;
    const auto found = std::ranges::find(attributes, name, &std::pair<std::wstring, std::wstring>::first);

    if (found == attributes.end()) {
        return {};
    }

    return found->second;
}

std::optional<uint64_t> unsignedAttribute(const XmlTree& tree, size_t node, std::wstring_view name)
{
    return parseUnsigned(xmlAttribute(tree, node, name));
}

// ---------------------------------------------------------------- DASH

struct DurationUnit
{
    wchar_t designator = 0;
    bool isTime = false; // after the 'T'
    double seconds = 0;
};

constexpr double SECONDS_PER_MINUTE = 60;
constexpr double SECONDS_PER_HOUR = 3600;
constexpr double SECONDS_PER_DAY = 86400;
constexpr double DAYS_PER_WEEK = 7;
constexpr double DAYS_PER_MONTH = 30;
constexpr double DAYS_PER_YEAR = 365;

constexpr std::array<DurationUnit, 7> DURATION_UNITS = {{
    {.designator = L'Y', .isTime = false, .seconds = DAYS_PER_YEAR * SECONDS_PER_DAY},
    {.designator = L'M', .isTime = false, .seconds = DAYS_PER_MONTH * SECONDS_PER_DAY},
    {.designator = L'W', .isTime = false, .seconds = DAYS_PER_WEEK * SECONDS_PER_DAY},
    {.designator = L'D', .isTime = false, .seconds = SECONDS_PER_DAY},
    {.designator = L'H', .isTime = true, .seconds = SECONDS_PER_HOUR},
    {.designator = L'M', .isTime = true, .seconds = SECONDS_PER_MINUTE},
    {.designator = L'S', .isTime = true, .seconds = 1},
}};

std::optional<double> unitSeconds(wchar_t designator, bool isTime)
{
    const auto found = std::ranges::find_if(DURATION_UNITS, [&](const DurationUnit& unit) {
        return unit.designator == designator && unit.isTime == isTime;
    });

    if (found == DURATION_UNITS.end()) {
        return std::nullopt;
    }

    return found->seconds;
}

// ISO 8601 duration ("PT1H2M3.5S", "P1DT2H") in seconds.
std::optional<double> parseIsoDuration(std::wstring_view text)
{
    if (!text.starts_with(L'P')) {
        return std::nullopt;
    }

    text.remove_prefix(1);
    double seconds = 0;
    bool isTime = false;

    while (!text.empty()) {
        if (text.front() == L'T') {
            isTime = true;
            text.remove_prefix(1);
            continue;
        }

        const size_t designator = text.find_first_of(L"YMWDHS");
        const std::optional<double> amount = toDouble(text.substr(0, designator));

        if (designator == std::wstring_view::npos || !amount) {
            return std::nullopt;
        }

        const std::optional<double> unit = unitSeconds(text.at(designator), isTime);

        if (!unit) {
            return std::nullopt;
        }

        seconds += *amount * *unit;
        text.remove_prefix(designator + 1);
    }

    if (seconds > MAX_DURATION_SECONDS) {
        return std::nullopt;
    }

    return seconds;
}

std::optional<double> durationAttribute(const XmlTree& tree, size_t node, std::wstring_view name)
{
    return parseIsoDuration(trim(xmlAttribute(tree, node, name)));
}

struct DashManifest
{
    XmlTree tree;
    size_t mpd = 0;
    size_t period = 0;
    std::wstring periodBase; // manifest URL with the MPD and Period BaseURLs applied
    double totalSeconds = 0;
};

struct RepresentationRef
{
    size_t set = 0;
    size_t representation = 0;
};

enum class MediaKind : uint8_t { Video, Audio, Other };

std::wstring withBaseUrl(const XmlTree& tree, size_t node, const std::wstring& parentBase)
{
    const std::optional<size_t> child = firstChild(tree, node, L"BaseURL");

    if (!child) {
        return parentBase;
    }

    const std::wstring text = trim(tree.at(*child).text);

    if (text.empty()) {
        return parentBase;
    }

    return resolveReference(parentBase, text);
}

std::optional<DashManifest> openManifest(std::string_view xml, const std::wstring& baseUrl)
{
    DashManifest manifest;
    manifest.tree = parseXml(xml);

    if (manifest.tree.empty()) {
        return std::nullopt;
    }

    const std::optional<size_t> mpd = firstChild(manifest.tree, 0, L"MPD");

    if (!mpd) {
        return std::nullopt;
    }

    const std::optional<size_t> period = firstChild(manifest.tree, *mpd, L"Period");

    if (!period) {
        return std::nullopt;
    }

    manifest.mpd = *mpd;
    manifest.period = *period;
    manifest.periodBase = withBaseUrl(manifest.tree, *period, withBaseUrl(manifest.tree, *mpd, baseUrl));
    manifest.totalSeconds =
        durationAttribute(manifest.tree, *period, L"duration")
            .value_or(durationAttribute(manifest.tree, *mpd, L"mediaPresentationDuration").value_or(0));

    return manifest;
}

// The Representation's own attribute, or the one its AdaptationSet gives to all.
std::wstring_view inheritedAttribute(const XmlTree& tree, const RepresentationRef& ref, std::wstring_view name)
{
    const std::wstring_view own = xmlAttribute(tree, ref.representation, name);

    if (!own.empty()) {
        return own;
    }

    return xmlAttribute(tree, ref.set, name);
}

MediaKind mediaKindOf(const XmlTree& tree, const RepresentationRef& ref)
{
    std::wstring type = toLower(inheritedAttribute(tree, ref, L"mimeType"));

    if (type.empty()) {
        type = toLower(inheritedAttribute(tree, ref, L"contentType"));
    }

    if (type.starts_with(L"video")) {
        return MediaKind::Video;
    }

    if (type.starts_with(L"audio")) {
        return MediaKind::Audio;
    }

    if (type.empty() && !inheritedAttribute(tree, ref, L"height").empty()) {
        return MediaKind::Video;
    }

    return MediaKind::Other;
}

bool isMainRole(const XmlTree& tree, size_t set)
{
    const std::vector<size_t> roles = childrenNamed(tree, set, L"Role");
    return std::ranges::any_of(roles, [&](size_t role) { return xmlAttribute(tree, role, L"value") == L"main"; });
}

void addRepresentation(StreamInfo& info, const XmlTree& tree, const RepresentationRef& ref,
                       const std::wstring& manifestUrl)
{
    const MediaKind kind = mediaKindOf(tree, ref);
    const std::wstring id(xmlAttribute(tree, ref.representation, L"id"));
    const uint64_t bandwidth = unsignedAttribute(tree, ref.representation, L"bandwidth").value_or(0);

    if (kind == MediaKind::Video && info.variants.size() < MAX_CHOICES) {
        info.variants.push_back(StreamVariant{.url = manifestUrl,
                                              .id = id,
                                              .bandwidth = bandwidth,
                                              .width = pictureSide(inheritedAttribute(tree, ref, L"width")),
                                              .height = pictureSide(inheritedAttribute(tree, ref, L"height")),
                                              .codecs = std::wstring(inheritedAttribute(tree, ref, L"codecs")),
                                              .audioGroup = L""});

        return;
    }

    if (kind != MediaKind::Audio || info.audios.size() >= MAX_CHOICES) {
        return;
    }

    const std::wstring language(inheritedAttribute(tree, ref, L"lang"));
    std::wstring name(inheritedAttribute(tree, ref, L"label"));

    if (name.empty()) {
        name = language;
    }

    info.audios.push_back(StreamAudio{.url = manifestUrl,
                                      .id = id,
                                      .groupId = std::wstring(xmlAttribute(tree, ref.set, L"id")),
                                      .language = language,
                                      .name = name,
                                      .bandwidth = bandwidth,
                                      .isDefault = isMainRole(tree, ref.set)});
}

std::optional<size_t> representationIn(const XmlTree& tree, size_t set, std::wstring_view id)
{
    const std::vector<size_t> representations = childrenNamed(tree, set, L"Representation");
    const auto found = std::ranges::find_if(
        representations, [&](size_t representation) { return xmlAttribute(tree, representation, L"id") == id; });

    if (found == representations.end()) {
        return std::nullopt;
    }

    return *found;
}

std::optional<RepresentationRef> findRepresentation(const XmlTree& tree, size_t period, std::wstring_view id)
{
    for (const size_t set : childrenNamed(tree, period, L"AdaptationSet")) {
        const std::optional<size_t> representation = representationIn(tree, set, id);

        if (representation) {
            return RepresentationRef{.set = set, .representation = *representation};
        }
    }

    return std::nullopt;
}

// "first-last" (inclusive), as in mediaRange and Initialization@range.
std::optional<ByteRange> parseDashRange(std::wstring_view text)
{
    const size_t dash = text.find(L'-');

    if (dash == std::wstring_view::npos) {
        return std::nullopt;
    }

    const std::optional<uint64_t> first = parseUnsigned(text.substr(0, dash));
    const std::optional<uint64_t> last = parseUnsigned(text.substr(dash + 1));

    if (!first || !last || *first > *last) {
        return std::nullopt;
    }

    return ByteRange{.first = *first, .last = *last};
}

// SegmentTemplate attributes: AdaptationSet values, overridden by the Representation's.
struct SegmentTemplate
{
    std::wstring media;
    std::wstring initialization;
    uint64_t startNumber = 1;
    uint64_t timescale = 1;
    uint64_t duration = 0;
    std::optional<size_t> timeline;
};

void overrideTemplate(SegmentTemplate& segments, const XmlTree& tree, size_t node)
{
    const std::wstring_view media = xmlAttribute(tree, node, L"media");
    const std::wstring_view initialization = xmlAttribute(tree, node, L"initialization");

    if (!media.empty()) {
        segments.media = media;
    }

    if (!initialization.empty()) {
        segments.initialization = initialization;
    }

    segments.startNumber = unsignedAttribute(tree, node, L"startNumber").value_or(segments.startNumber);
    segments.timescale =
        std::max<uint64_t>(unsignedAttribute(tree, node, L"timescale").value_or(segments.timescale), 1);
    segments.duration = unsignedAttribute(tree, node, L"duration").value_or(segments.duration);
    const std::optional<size_t> timeline = firstChild(tree, node, L"SegmentTimeline");

    if (timeline) {
        segments.timeline = timeline;
    }
}

// Period, then AdaptationSet, then Representation: the closest level wins.
std::optional<SegmentTemplate> findTemplate(const XmlTree& tree, std::span<const size_t> levels)
{
    std::optional<SegmentTemplate> found;

    for (const size_t level : levels) {
        const std::optional<size_t> node = firstChild(tree, level, L"SegmentTemplate");

        if (!node) {
            continue;
        }

        if (!found) {
            found.emplace();
        }

        overrideTemplate(*found, tree, *node);
    }

    return found;
}

std::optional<size_t> closestChild(const XmlTree& tree, std::span<const size_t> levels, std::wstring_view name)
{
    std::optional<size_t> found;

    for (const size_t level : levels) {
        const std::optional<size_t> node = firstChild(tree, level, name);

        if (node) {
            found = node;
        }
    }

    return found;
}

struct TemplateValues
{
    std::wstring_view representationId;
    uint64_t bandwidth = 0;
    uint64_t number = 0;
    uint64_t time = 0;
};

// "%05d" -> 5; anything else -> 0 (no padding).
size_t templateWidth(std::wstring_view format)
{
    if (format.size() < 2 || !format.starts_with(L'%') || !format.ends_with(L'd')) {
        return 0;
    }

    const std::optional<uint64_t> width = parseUnsigned(format.substr(1, format.size() - 2));

    if (!width) {
        return 0;
    }

    return static_cast<size_t>(std::min<uint64_t>(*width, MAX_TEMPLATE_WIDTH));
}

std::wstring paddedNumber(uint64_t value, size_t width)
{
    return std::format(L"{:0{}}", value, width);
}

// Value of one "$Name%05d$" identifier ("$$" is a dollar sign).
std::wstring templateValue(std::wstring_view identifier, const TemplateValues& values)
{
    if (identifier.empty()) {
        return L"$";
    }

    const size_t percent = std::min(identifier.find(L'%'), identifier.size());
    const std::wstring_view name = identifier.substr(0, percent);
    const size_t width = templateWidth(identifier.substr(percent));

    if (name == L"RepresentationID") {
        return std::wstring(values.representationId);
    }

    if (name == L"Number") {
        return paddedNumber(values.number, width);
    }

    if (name == L"Bandwidth") {
        return paddedNumber(values.bandwidth, width);
    }

    if (name == L"Time") {
        return paddedNumber(values.time, width);
    }

    return L"$" + std::wstring(identifier) + L"$";
}

std::wstring expandTemplate(std::wstring_view pattern, const TemplateValues& values)
{
    std::wstring result;
    size_t position = 0;

    while (position < pattern.size()) {
        const size_t open = pattern.find(L'$', position);
        const size_t close = pattern.find(L'$', std::min(open, pattern.size() - 1) + 1);

        if (open == std::wstring_view::npos || close == std::wstring_view::npos) {
            result.append(pattern.substr(position));
            return result;
        }

        result.append(pattern.substr(position, open - position));
        result.append(templateValue(pattern.substr(open + 1, close - open - 1), values));
        position = close + 1;
    }

    return result;
}

struct TemplateJob
{
    const XmlTree* tree = nullptr;
    SegmentTemplate segments;
    std::wstring baseUrl; // with every BaseURL level applied
    std::wstring representationId;
    uint64_t bandwidth = 0;
    double totalSeconds = 0;
};

struct TimelineCursor
{
    uint64_t time = 0;
    uint64_t number = 0;
    uint64_t ticks = 0; // sum of the durations, for the track length
};

bool addTemplatePiece(StreamTrack& track, const TemplateJob& job, uint64_t number, uint64_t time)
{
    if (track.pieces.size() >= MAX_PIECES) {
        return false;
    }

    const TemplateValues values{
        .representationId = job.representationId, .bandwidth = job.bandwidth, .number = number, .time = time};
    track.pieces.push_back(StreamPiece{.url = resolveReference(job.baseUrl, expandTemplate(job.segments.media, values)),
                                       .range = std::nullopt,
                                       .keyUrl = L"",
                                       .iv = std::nullopt,
                                       .sequence = number});

    return true;
}

// How many extra times an <S> repeats. r="-1" means "until the end of the period".
std::optional<uint64_t> repeatCount(const XmlTree& tree, size_t entry, const TemplateJob& job, uint64_t start)
{
    const std::wstring repeat = trim(xmlAttribute(tree, entry, L"r"));
    const uint64_t duration = unsignedAttribute(tree, entry, L"d").value_or(1);

    if (repeat.empty()) {
        return 0;
    }

    if (!repeat.starts_with(L'-')) {
        return parseUnsigned(repeat);
    }

    const double endTicks = job.totalSeconds * static_cast<double>(job.segments.timescale);
    const double left = (endTicks - static_cast<double>(start)) / static_cast<double>(duration);

    if (left <= 1 || left > static_cast<double>(MAX_PIECES)) {
        return 0;
    }

    return static_cast<uint64_t>(std::ceil(left - COUNT_TOLERANCE)) - 1;
}

bool appendTimelineEntry(StreamTrack& track, const TemplateJob& job, TimelineCursor& cursor, size_t entry)
{
    const XmlTree& tree = *job.tree;
    const std::optional<uint64_t> duration = unsignedAttribute(tree, entry, L"d");
    cursor.time = unsignedAttribute(tree, entry, L"t").value_or(cursor.time);
    const std::optional<uint64_t> repeats = repeatCount(tree, entry, job, cursor.time);

    if (!duration || *duration == 0 || !repeats || *repeats >= MAX_PIECES) {
        return false;
    }

    constexpr uint64_t LIMIT = std::numeric_limits<uint64_t>::max();

    for (uint64_t i = 0; i <= *repeats; ++i) {
        if (cursor.time > LIMIT - *duration || cursor.ticks > LIMIT - *duration ||
            !addTemplatePiece(track, job, cursor.number, cursor.time)) {
            return false;
        }

        cursor.time += *duration;
        cursor.ticks += *duration;
        ++cursor.number;
    }

    return true;
}

std::optional<StreamTrack> timelineTrack(const TemplateJob& job, size_t timeline)
{
    StreamTrack track;
    TimelineCursor cursor{.time = 0, .number = job.segments.startNumber, .ticks = 0};

    for (const size_t entry : childrenNamed(*job.tree, timeline, L"S")) {
        if (!appendTimelineEntry(track, job, cursor, entry)) {
            return std::nullopt;
        }
    }

    track.durationSeconds = static_cast<double>(cursor.ticks) / static_cast<double>(job.segments.timescale);

    return track;
}

// No timeline: as many pieces of `duration` as fit in the period, the last one possibly shorter.
std::optional<StreamTrack> numberedTrack(const TemplateJob& job)
{
    const SegmentTemplate& segments = job.segments;

    if (segments.duration == 0 || job.totalSeconds <= 0) {
        return std::nullopt;
    }

    const double pieceSeconds = static_cast<double>(segments.duration) / static_cast<double>(segments.timescale);
    const double count = std::ceil((job.totalSeconds / pieceSeconds) - COUNT_TOLERANCE);

    if (count < 1 || count > static_cast<double>(MAX_PIECES)) {
        return std::nullopt;
    }

    StreamTrack track;
    const auto total = static_cast<uint64_t>(count);

    for (uint64_t i = 0; i < total; ++i) {
        if (!addTemplatePiece(track, job, segments.startNumber + i, i * segments.duration)) {
            return std::nullopt;
        }
    }

    track.durationSeconds = job.totalSeconds;

    return track;
}

std::optional<StreamTrack> templateTrack(const TemplateJob& job)
{
    const SegmentTemplate& segments = job.segments;

    if (segments.media.empty()) {
        return std::nullopt;
    }

    std::optional<StreamTrack> track;

    if (segments.timeline) {
        track = timelineTrack(job, *segments.timeline);
    }

    if (!segments.timeline) {
        track = numberedTrack(job);
    }

    if (!track || segments.initialization.empty()) {
        return track;
    }

    const TemplateValues values{.representationId = job.representationId,
                                .bandwidth = job.bandwidth,
                                .number = segments.startNumber,
                                .time = 0};
    track->init = StreamPiece{.url = resolveReference(job.baseUrl, expandTemplate(segments.initialization, values))};

    return track;
}

// A missing sourceURL / media means "the BaseURL itself".
std::wstring pieceUrl(const std::wstring& base, std::wstring_view reference)
{
    if (trim(reference).empty()) {
        return base;
    }

    return resolveReference(base, trim(reference));
}

double listSeconds(const XmlTree& tree, size_t list, size_t count)
{
    const double timescale =
        static_cast<double>(std::max<uint64_t>(unsignedAttribute(tree, list, L"timescale").value_or(1), 1));
    const double duration = static_cast<double>(unsignedAttribute(tree, list, L"duration").value_or(0));

    return duration / timescale * static_cast<double>(count);
}

std::optional<StreamTrack> listTrack(const XmlTree& tree, size_t list, const std::wstring& base, double totalSeconds)
{
    StreamTrack track;
    const std::optional<size_t> init = firstChild(tree, list, L"Initialization");

    if (init) {
        track.init = StreamPiece{.url = pieceUrl(base, xmlAttribute(tree, *init, L"sourceURL")),
                                 .range = parseDashRange(xmlAttribute(tree, *init, L"range"))};
    }

    for (const size_t segment : childrenNamed(tree, list, L"SegmentURL")) {
        if (track.pieces.size() >= MAX_PIECES) {
            return std::nullopt;
        }

        track.pieces.push_back(StreamPiece{.url = pieceUrl(base, xmlAttribute(tree, segment, L"media")),
                                           .range = parseDashRange(xmlAttribute(tree, segment, L"mediaRange")),
                                           .keyUrl = L"",
                                           .iv = std::nullopt,
                                           .sequence = track.pieces.size()});
    }

    track.durationSeconds = totalSeconds;

    if (totalSeconds <= 0) {
        track.durationSeconds = listSeconds(tree, list, track.pieces.size());
    }

    return track;
}

// SegmentBase or a bare BaseURL: the whole file in one piece (its index and init are inside it).
std::optional<StreamTrack> singleFileTrack(const std::wstring& base, const std::wstring& manifestUrl,
                                           double totalSeconds)
{
    if (base == manifestUrl) {
        return std::nullopt;
    }

    StreamTrack track;
    track.pieces.push_back(StreamPiece{.url = base});
    track.durationSeconds = totalSeconds;

    return track;
}

std::optional<StreamTrack> representationTrack(const DashManifest& manifest, const RepresentationRef& ref,
                                               const std::wstring& manifestUrl)
{
    const XmlTree& tree = manifest.tree;
    const std::wstring base = withBaseUrl(tree, ref.representation, withBaseUrl(tree, ref.set, manifest.periodBase));
    const std::array<size_t, 3> levels = {manifest.period, ref.set, ref.representation};
    const std::optional<SegmentTemplate> segments = findTemplate(tree, levels);

    if (segments) {
        return templateTrack(
            TemplateJob{.tree = &tree,
                        .segments = *segments,
                        .baseUrl = base,
                        .representationId = std::wstring(xmlAttribute(tree, ref.representation, L"id")),
                        .bandwidth = unsignedAttribute(tree, ref.representation, L"bandwidth").value_or(0),
                        .totalSeconds = manifest.totalSeconds});
    }

    const std::optional<size_t> list = closestChild(tree, levels, L"SegmentList");

    if (list) {
        return listTrack(tree, *list, base, manifest.totalSeconds);
    }

    return singleFileTrack(base, manifestUrl, manifest.totalSeconds);
}

bool hasContentProtection(const XmlTree& tree)
{
    return std::ranges::any_of(tree, [](const XmlNode& node) { return node.name == L"ContentProtection"; });
}

bool isDynamic(const DashManifest& manifest)
{
    return xmlAttribute(manifest.tree, manifest.mpd, L"type") == L"dynamic";
}

} // namespace

std::optional<StreamKind> streamKindOf(const std::wstring& url, const std::wstring& contentType)
{
    const std::wstring type = toLower(trim(std::wstring_view(contentType).substr(0, contentType.find(L';'))));
    const auto known = std::ranges::find(CONTENT_TYPES, type, &std::pair<std::wstring_view, StreamKind>::first);

    if (known != CONTENT_TYPES.end()) {
        return known->second;
    }

    const std::wstring path = lowerPathOf(url);

    if (path.ends_with(L".m3u8")) {
        return StreamKind::Hls;
    }

    if (path.ends_with(L".mpd")) {
        return StreamKind::Dash;
    }

    return std::nullopt;
}

bool isHlsText(std::string_view text)
{
    return trimView(withoutBom(text)).starts_with(HLS_HEADER);
}

bool isHlsMaster(std::string_view text)
{
    if (!isHlsText(text) || text.size() > MAX_TEXT_BYTES) {
        return false;
    }

    bool hasVariant = false;
    forEachLine(text, [&](std::string_view line) { hasVariant = hasVariant || line.starts_with(TAG_STREAM_INF); });

    return hasVariant;
}

StreamInfo parseHlsMaster(std::string_view text, const std::wstring& baseUrl)
{
    if (!isHlsText(text) || text.size() > MAX_TEXT_BYTES) {
        return {};
    }

    if (!isHlsMaster(text)) {
        return mediaPlaylistInfo(text, baseUrl);
    }

    MasterState state;
    forEachLine(text, [&](std::string_view line) { readMasterLine(state, line, baseUrl); });
    std::ranges::stable_sort(state.info.variants, isBetterVariant);

    return std::move(state.info);
}

StreamTrack parseHlsMedia(std::string_view text, const std::wstring& baseUrl)
{
    if (!isHlsText(text) || text.size() > MAX_TEXT_BYTES) {
        return {};
    }

    MediaState state;
    forEachLine(text, [&](std::string_view line) { readMediaLine(state, line, baseUrl); });

    if (state.isTooLong) {
        return {};
    }

    StreamTrack track = std::move(state.track);
    const StreamInfo info = mediaPlaylistInfo(text, baseUrl);
    track.fragmentedMp4 =
        track.init.has_value() || (!track.pieces.empty() && hasMp4Extension(track.pieces.front().url));
    track.drm = info.drm;
    track.isLive = info.isLive;

    return track;
}

StreamInfo parseDashManifest(std::string_view xml, const std::wstring& baseUrl)
{
    StreamInfo info;
    info.kind = StreamKind::Dash;
    const std::optional<DashManifest> manifest = openManifest(xml, baseUrl);

    if (!manifest) {
        return info;
    }

    const XmlTree& tree = manifest->tree;
    info.isLive = isDynamic(*manifest);
    info.drm = hasContentProtection(tree);

    for (const size_t set : childrenNamed(tree, manifest->period, L"AdaptationSet")) {
        for (const size_t representation : childrenNamed(tree, set, L"Representation")) {
            addRepresentation(info, tree, RepresentationRef{.set = set, .representation = representation}, baseUrl);
        }
    }

    std::ranges::stable_sort(info.variants, isBetterVariant);
    std::ranges::stable_sort(info.audios, std::ranges::greater{}, &StreamAudio::bandwidth);

    return info;
}

StreamTrack dashTrack(std::string_view xml, const std::wstring& baseUrl, const std::wstring& representationId)
{
    const std::optional<DashManifest> manifest = openManifest(xml, baseUrl);

    if (!manifest) {
        return {};
    }

    const std::optional<RepresentationRef> ref = findRepresentation(manifest->tree, manifest->period, representationId);

    if (!ref) {
        return {};
    }

    StreamTrack track = representationTrack(*manifest, *ref, baseUrl).value_or(StreamTrack{});
    const std::wstring mimeType = toLower(inheritedAttribute(manifest->tree, *ref, L"mimeType"));
    track.fragmentedMp4 = track.init.has_value() || mimeType.find(L"mp4") != std::wstring::npos;
    track.drm = hasContentProtection(manifest->tree);
    track.isLive = isDynamic(*manifest);

    return track;
}

std::wstring variantLabel(const StreamVariant& variant)
{
    if (variant.height > 0) {
        return std::format(L"{}p", variant.height);
    }

    if (static_cast<double>(variant.bandwidth) >= BITS_PER_MEGABIT) {
        return std::format(L"{:.1f} Mbps", static_cast<double>(variant.bandwidth) / BITS_PER_MEGABIT);
    }

    if (variant.bandwidth > 0) {
        return std::format(L"{} kbps", variant.bandwidth / BITS_PER_KILOBIT);
    }

    return {};
}

} // namespace dl
