#include "Check.h"

#include "ReleaseNotes.h"

// The update window shows the GitHub release notes; they are written in simple Markdown.

TEST_CASE(releaseNotesSplitHeadingsParagraphsAndBullets)
{
    const auto notes = dl::parseReleaseNotes(L"## What is new\r\nFaster windows.\r\n\r\n- One\n* Two\n");

    CHECK_EQ(notes.size(), size_t{4});
    CHECK(notes.at(0).kind == dl::NoteKind::Heading);
    CHECK_EQ(notes.at(0).text, L"What is new");
    CHECK(notes.at(1).kind == dl::NoteKind::Paragraph);
    CHECK_EQ(notes.at(1).text, L"Faster windows.");
    CHECK(notes.at(2).kind == dl::NoteKind::Bullet);
    CHECK_EQ(notes.at(2).text, L"One");
    CHECK(notes.at(3).kind == dl::NoteKind::Bullet);
    CHECK_EQ(notes.at(3).text, L"Two");
}

TEST_CASE(releaseNotesDropMarkupButKeepText)
{
    const auto notes = dl::parseReleaseNotes(L"- **Bold** and `code` with [a link](https://example.com).");

    CHECK_EQ(notes.size(), size_t{1});
    CHECK_EQ(notes.at(0).text, L"Bold and code with a link.");
}

TEST_CASE(releaseNotesSurviveEmptyAndBrokenInput)
{
    CHECK(dl::parseReleaseNotes(L"").empty());
    CHECK(dl::parseReleaseNotes(L"\n \r\n\t\n").empty());
    CHECK(dl::parseReleaseNotes(L"###").empty());

    const auto broken = dl::parseReleaseNotes(L"see [unfinished link(");
    CHECK_EQ(broken.size(), size_t{1});
    CHECK_EQ(broken.at(0).text, L"see [unfinished link(");
}
