#include "Check.h"

#include "Localization.h"

#include <windows.h>

#include <algorithm>

namespace {

bool hasLanguage(const std::wstring& tag)
{
    const std::vector<dl::LanguageInfo> languages = dl::availableLanguages();
    return std::any_of(languages.begin(), languages.end(), [&tag](const dl::LanguageInfo& info) { return info.tag == tag; });
}

}  // namespace

TEST_CASE(threeLanguagesAreEmbedded)
{
    CHECK(hasLanguage(L"en-US"));
    CHECK(hasLanguage(L"pt-BR"));
    CHECK(hasLanguage(L"es"));
}

TEST_CASE(languagesShowTheirOwnNames)
{
    for (const dl::LanguageInfo& language : dl::availableLanguages()) {
        CHECK(!language.name.empty());
        CHECK(language.name != language.tag);
    }
}

TEST_CASE(exactAndRegionalTagsAreMatched)
{
    dl::useLanguage(L"pt-BR");
    CHECK_EQ(dl::currentLanguage(), L"pt-BR");
    dl::useLanguage(L"PT-br");
    CHECK_EQ(dl::currentLanguage(), L"pt-BR");
    dl::useLanguage(L"pt-PT");
    CHECK_EQ(dl::currentLanguage(), L"pt-BR");
    dl::useLanguage(L"es-MX");
    CHECK_EQ(dl::currentLanguage(), L"es");
    dl::useLanguage(L"en-GB");
    CHECK_EQ(dl::currentLanguage(), L"en-US");
    dl::useLanguage(L"en-US");
}

TEST_CASE(unknownLanguageFollowsWindows)
{
    dl::useLanguage(L"xx-YY");
    CHECK_EQ(dl::currentLanguage(), dl::systemLanguage());
    dl::useLanguage(L"");
    CHECK_EQ(dl::currentLanguage(), dl::systemLanguage());
    dl::useLanguage(L"en-US");
}

TEST_CASE(systemLanguageIsAlwaysAvailable)
{
    CHECK(hasLanguage(dl::systemLanguage()));
}

TEST_CASE(textsChangeWithLanguage)
{
    dl::useLanguage(L"en-US");
    CHECK_EQ(dl::tr("main.add"), L"Add");
    dl::useLanguage(L"pt-BR");
    CHECK_EQ(dl::tr("main.add"), L"Adicionar");
    dl::useLanguage(L"es");
    CHECK_EQ(dl::tr("main.add"), L"Agregar");
    dl::useLanguage(L"en-US");
}

TEST_CASE(missingKeyShowsTheKey)
{
    CHECK_EQ(dl::tr("nao.existe"), L"nao.existe");
}

TEST_CASE(placeholdersAreFilled)
{
    dl::useLanguage(L"en-US");
    CHECK_EQ(dl::trf("progress.connections", 8), L"8 connections");
    CHECK_EQ(dl::trf("progress.of", L"1 MB", L"2 MB"), L"1 MB of 2 MB");
}

TEST_CASE(brokenTranslationDoesNotCrash)
{
    // A key without fields that gets arguments, or with fewer fields than expected, does not throw.
    CHECK_EQ(dl::trf("main.add", 1, 2, 3), L"Add");
    CHECK_EQ(dl::trf("progress.of", 1), L"{} of {}");
}

TEST_CASE(environmentVariableForcesLanguage)
{
    SetEnvironmentVariableW(L"DOWNLOADER_LANGUAGE", L"es");
    dl::useLanguage(L"pt-BR");
    CHECK_EQ(dl::currentLanguage(), L"es");
    SetEnvironmentVariableW(L"DOWNLOADER_LANGUAGE", nullptr);
    dl::useLanguage(L"en-US");
    CHECK_EQ(dl::currentLanguage(), L"en-US");
}
