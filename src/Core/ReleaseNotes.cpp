#include "ReleaseNotes.h"

#include <algorithm>
#include <array>

namespace dl {

namespace {

constexpr std::wstring_view SPACES = L" \t\r";
constexpr std::array<std::wstring_view, 2> BULLET_MARKS = {L"- ", L"* "};
constexpr std::array<std::wstring_view, 3> EMPHASIS_MARKS = {L"**", L"__", L"`"};

std::wstring_view trimmed(std::wstring_view text)
{
    const size_t start = text.find_first_not_of(SPACES);

    if (start == std::wstring_view::npos) {
        return {};
    }

    const size_t end = text.find_last_not_of(SPACES);

    return text.substr(start, end - start + 1);
}

void removeAll(std::wstring& text, std::wstring_view mark)
{
    size_t found = text.find(mark);

    while (found != std::wstring::npos) {
        text.erase(found, mark.size());
        found = text.find(mark, found);
    }
}

// "[text](address)" becomes "text".
void keepLinkText(std::wstring& text)
{
    size_t open = text.find(L'[');

    while (open != std::wstring::npos) {
        const size_t middle = text.find(L"](", open);

        if (middle == std::wstring::npos) {
            return;
        }

        const size_t close = text.find(L')', middle);

        if (close == std::wstring::npos) {
            return;
        }

        text = text.substr(0, open) + text.substr(open + 1, middle - open - 1) + text.substr(close + 1);
        open = text.find(L'[', open);
    }
}

std::wstring plainText(std::wstring_view markdown)
{
    std::wstring text(markdown);
    keepLinkText(text);

    for (const std::wstring_view mark : EMPHASIS_MARKS) {
        removeAll(text, mark);
    }

    return text;
}

bool startsWithBullet(std::wstring_view line)
{
    return std::ranges::any_of(BULLET_MARKS, [line](std::wstring_view mark) { return line.starts_with(mark); });
}

NoteLine noteFrom(std::wstring_view line)
{
    if (line.starts_with(L'#')) {
        const size_t textStart = line.find_first_not_of(L'#');

        if (textStart == std::wstring_view::npos) {
            return {.kind = NoteKind::Heading, .text = {}};
        }

        return {.kind = NoteKind::Heading, .text = plainText(trimmed(line.substr(textStart)))};
    }

    if (startsWithBullet(line)) {
        return {.kind = NoteKind::Bullet, .text = plainText(trimmed(line.substr(2)))};
    }

    return {.kind = NoteKind::Paragraph, .text = plainText(line)};
}

}  // namespace

std::vector<NoteLine> parseReleaseNotes(std::wstring_view markdown)
{
    std::vector<NoteLine> notes;
    size_t start = 0;

    while (start <= markdown.size()) {
        size_t end = markdown.find(L'\n', start);

        if (end == std::wstring_view::npos) {
            end = markdown.size();
        }

        const std::wstring_view line = trimmed(markdown.substr(start, end - start));
        start = end + 1;

        if (line.empty()) {
            continue;
        }

        NoteLine note = noteFrom(line);

        if (!note.text.empty()) {
            notes.push_back(std::move(note));
        }
    }

    return notes;
}

}  // namespace dl
