#include "Check.h"

#include "Localization.h"
#include "Text.h"

// Nomes de arquivo vindos do servidor ou da URL: nunca saem da pasta escolhida nem enganam o usuário.

TEST_CASE(sanitizeKeepsNormalNames)
{
    CHECK_EQ(dl::sanitizeFileName(L"relatório 2026.pdf"), L"relatório 2026.pdf");
}

TEST_CASE(sanitizeBlocksPathTraversal)
{
    CHECK_EQ(dl::sanitizeFileName(L"../../Windows/System32/x.dll"), L".._.._Windows_System32_x.dll");
    CHECK_EQ(dl::sanitizeFileName(L"..\\..\\boot.ini"), L".._.._boot.ini");
    CHECK_EQ(dl::sanitizeFileName(L"C:\\Users\\x.exe"), L"C__Users_x.exe");
    CHECK_EQ(dl::sanitizeFileName(L".."), L"download");
}

TEST_CASE(sanitizeBlocksStreamsAndInvalidChars)
{
    CHECK_EQ(dl::sanitizeFileName(L"a.txt:Zone.Identifier"), L"a.txt_Zone.Identifier");
    CHECK_EQ(dl::sanitizeFileName(L"a<b>c|d?e*f\"g"), L"a_b_c_d_e_f_g");
    CHECK_EQ(dl::sanitizeFileName(L"linha\r\nnova\t.txt"), L"linha__nova_.txt");
}

TEST_CASE(sanitizeHandlesReservedAndEmptyNames)
{
    CHECK_EQ(dl::sanitizeFileName(L"CON"), L"_CON");
    CHECK_EQ(dl::sanitizeFileName(L"nul.txt"), L"_nul.txt");
    CHECK_EQ(dl::sanitizeFileName(L"lpt1.zip"), L"_lpt1.zip");
    CHECK_EQ(dl::sanitizeFileName(L""), L"download");
    CHECK_EQ(dl::sanitizeFileName(L"   "), L"download");
    CHECK_EQ(dl::sanitizeFileName(L"arquivo.zip. . "), L"arquivo.zip");
}

TEST_CASE(sanitizeRemovesDirectionTricks)
{
    // "foto<RLO>gpj.exe" apareceria como "fotoexe.jpg" no Explorer.
    CHECK_EQ(dl::sanitizeFileName(L"foto\x202Egpj.exe"), L"fotogpj.exe");
    CHECK_EQ(dl::sanitizeFileName(L"\x2066nota\x2069.pdf"), L"nota.pdf");
}

TEST_CASE(sanitizeLimitsLength)
{
    const std::wstring longName(500, L'a');

    CHECK(dl::sanitizeFileName(longName).size() <= 200);
}

TEST_CASE(fileNameFromUrlUsesLastSegment)
{
    CHECK_EQ(dl::fileNameFromUrl(L"https://exemplo.com/a/b/arquivo.zip?x=1#y"), L"arquivo.zip");
    CHECK_EQ(dl::fileNameFromUrl(L"https://exemplo.com/a/meu%20arquivo.zip"), L"meu arquivo.zip");
    CHECK_EQ(dl::fileNameFromUrl(L"https://exemplo.com"), L"");
    CHECK_EQ(dl::fileNameFromUrl(L"https://exemplo.com/pasta/"), L"");
}

TEST_CASE(contentDispositionReadsBothForms)
{
    CHECK_EQ(dl::fileNameFromContentDisposition(L"attachment; filename=\"plano.pdf\""), L"plano.pdf");
    CHECK_EQ(dl::fileNameFromContentDisposition(L"attachment; filename=plano.pdf"), L"plano.pdf");
    CHECK_EQ(dl::fileNameFromContentDisposition(L"attachment; filename*=UTF-8''relat%C3%B3rio.pdf"), L"relatório.pdf");
    CHECK_EQ(dl::fileNameFromContentDisposition(L"inline"), L"");
}

TEST_CASE(contentDispositionTraversalIsSanitizedLater)
{
    const std::wstring raw = dl::fileNameFromContentDisposition(L"attachment; filename=\"../../evil.exe\"");

    CHECK_EQ(dl::sanitizeFileName(raw), L".._.._evil.exe");
}

TEST_CASE(parseUnsignedRejectsGarbageAndOverflow)
{
    CHECK_EQ(dl::parseUnsigned(L" 1234 "), std::optional<uint64_t>(1234));
    CHECK_EQ(dl::parseUnsigned(L"18446744073709551615"), std::optional<uint64_t>(UINT64_MAX));
    CHECK(!dl::parseUnsigned(L"18446744073709551616"));
    CHECK(!dl::parseUnsigned(L"99999999999999999999999"));
    CHECK(!dl::parseUnsigned(L"-1"));
    CHECK(!dl::parseUnsigned(L"12a"));
    CHECK(!dl::parseUnsigned(L""));
}

TEST_CASE(percentDecodeHandlesUtf8AndBrokenEscapes)
{
    CHECK_EQ(dl::percentDecode(L"a%20b"), L"a b");
    CHECK_EQ(dl::percentDecode(L"%C3%A7"), L"ç");
    CHECK_EQ(dl::percentDecode(L"100%"), L"100%");
    CHECK_EQ(dl::percentDecode(L"%zz"), L"%zz");
}

TEST_CASE(controlCharsCannotInjectHeaders)
{
    CHECK_EQ(dl::withoutControlChars(L"a=1\r\nX-Injetado: sim"), L"a=1X-Injetado: sim");
    CHECK_EQ(dl::withoutControlChars(L"normal"), L"normal");
}

TEST_CASE(jsonEscapingIsComplete)
{
    CHECK_EQ(dl::jsonEscaped(L"C:\\pasta\\\"x\""), std::string("C:\\\\pasta\\\\\\\"x\\\""));
    CHECK_EQ(dl::jsonEscaped(L"a\nb"), std::string("a\\u000ab"));
}

TEST_CASE(formatBytesFollowsLanguage)
{
    dl::useLanguage(L"en-US");
    CHECK_EQ(dl::formatBytes(512), L"512 B");
    CHECK_EQ(dl::formatBytes(1536), L"1.5 KB");
    dl::useLanguage(L"pt-BR");
    CHECK_EQ(dl::formatBytes(1536), L"1,5 KB");
    dl::useLanguage(L"en-US");
}

TEST_CASE(formatDurationUsesUnits)
{
    CHECK_EQ(dl::formatDuration(45), L"45 s");
    CHECK_EQ(dl::formatDuration(200), L"3 min 20 s");
    CHECK_EQ(dl::formatDuration(7500), L"2 h 05 min");
}
