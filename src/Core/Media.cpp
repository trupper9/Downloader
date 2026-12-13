#include "Media.h"

#include <array>

namespace dl {

namespace {

struct MediaText
{
    MediaKind kind;
    std::wstring_view key;
};

constexpr std::array<MediaText, 4> MEDIA_TEXTS = {{
    {.kind = MediaKind::File, .key = L"file"},
    {.kind = MediaKind::Hls, .key = L"hls"},
    {.kind = MediaKind::Dash, .key = L"dash"},
    {.kind = MediaKind::Site, .key = L"site"},
}};

} // namespace

std::wstring mediaKey(MediaKind kind)
{
    for (const MediaText& text : MEDIA_TEXTS) {
        if (text.kind == kind) {
            return std::wstring(text.key);
        }
    }

    return L"file";
}

std::optional<MediaKind> mediaFromKey(const std::wstring& key)
{
    for (const MediaText& text : MEDIA_TEXTS) {
        if (text.key == key) {
            return text.kind;
        }
    }

    return std::nullopt;
}

} // namespace dl
