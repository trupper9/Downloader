#ifndef DOWNLOADER_CORE_RELEASE_NOTES_H
#define DOWNLOADER_CORE_RELEASE_NOTES_H

#include <string>
#include <string_view>
#include <vector>

namespace dl {

enum class NoteKind {
    Heading,
    Paragraph,
    Bullet,
};

struct NoteLine {
    NoteKind kind = NoteKind::Paragraph;
    std::wstring text;
};

// Turns release notes written in simple Markdown (headings, paragraphs and "-" lists) into plain
// lines the update window can show. Bold, code and link markup are removed; the link text stays.
std::vector<NoteLine> parseReleaseNotes(std::wstring_view markdown);

}  // namespace dl

#endif  // DOWNLOADER_CORE_RELEASE_NOTES_H
