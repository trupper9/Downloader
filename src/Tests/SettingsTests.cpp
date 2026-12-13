#include "Check.h"
#include "DownloadManager.h"
#include "Localization.h"
#include "Settings.h"
#include "TestFiles.h"

namespace {

constexpr uint64_t KILOBYTE = 1024;

// Name of the category a file would get, or empty when none matches.
std::wstring categoryName(const dl::Settings& settings, const std::wstring& fileName)
{
    const std::optional<dl::Category> category = dl::categoryFor(settings, fileName);

    if (!category) {
        return {};
    }

    return category->name;
}

} // namespace

// Settings: defaults, save/load, and the derived rules (category, sites, connections, logins).

namespace {

dl::Settings sampleSettings()
{
    dl::Settings settings = dl::defaultSettings();
    settings.categories = {
        dl::Category{.name = L"Vídeo", .extensions = {L"mp4", L"mkv"}, .directory = L"D:\\Videos"},
        dl::Category{.name = L"Compactados", .extensions = {L"zip", L"r0*"}, .directory = L"D:\\Zips"}};
    settings.serverConnections = {dl::ServerConnections{.host = L"*.lento.com", .connections = 2}};
    settings.connectionsPerDownload = 8;
    settings.ignoredSites = {L"*.ignorado.com", L"exato.com"};
    settings.captureExtensions = {L"zip", L"exe", L"r0*"};
    settings.logins = {dl::SiteLogin{.site = L"arquivos.com/privado", .user = L"ana", .password = L"segredo"}};

    return settings;
}

} // namespace

TEST_CASE(defaultsAreSensible)
{
    const dl::Settings settings = dl::defaultSettings();

    CHECK(!settings.defaultDirectory.empty());
    CHECK(!settings.captureExtensions.empty());
    CHECK_EQ(static_cast<int>(settings.categories.size()), 5);
    CHECK(settings.checkUpdates);
    CHECK(settings.language.empty());
}

TEST_CASE(defaultCategoriesFollowLanguage)
{
    dl::useLanguage(L"es");
    CHECK_EQ(dl::defaultSettings().categories.front().name, L"Comprimidos");
    dl::useLanguage(L"en-US");
    CHECK_EQ(dl::defaultSettings().categories.front().name, L"Compressed");
}

TEST_CASE(generalCategoryIsShownTranslated)
{
    dl::useLanguage(L"en-US");
    CHECK_EQ(dl::categoryLabel(std::wstring(dl::GENERAL_CATEGORY)), L"General");
    CHECK_EQ(dl::categoryLabel(L""), L"General");
    CHECK_EQ(dl::categoryLabel(L"Minha"), L"Minha");
}

TEST_CASE(settingsRoundTrip)
{
    const TempFolder folder;
    const std::wstring path = folder.file(L"settings.txt");
    dl::Settings settings = sampleSettings();
    settings.language = L"es";
    settings.speedLimitBytes = 123456;
    settings.theme = dl::AppTheme::Dark;
    settings.duplicates = dl::DuplicatePolicy::Rename;

    CHECK(dl::saveSettings(path, settings));
    const dl::Settings loaded = dl::loadSettings(path);

    CHECK_EQ(loaded.language, L"es");
    CHECK_EQ(loaded.speedLimitBytes, uint64_t{123456});
    CHECK(loaded.theme == dl::AppTheme::Dark);
    CHECK(loaded.duplicates == dl::DuplicatePolicy::Rename);
    CHECK_EQ(static_cast<int>(loaded.categories.size()), 2);
    CHECK_EQ(loaded.logins.front().password, L"segredo");
}

TEST_CASE(passwordsAreNotStoredInPlainText)
{
    const TempFolder folder;
    dl::saveSettings(folder.file(L"settings.txt"), sampleSettings());

    CHECK(folder.read(L"settings.txt").find("segredo") == std::string::npos);
}

TEST_CASE(missingSettingsFileGivesDefaults)
{
    const TempFolder folder;

    CHECK_EQ(dl::loadSettings(folder.file(L"nada.txt")).connectionsPerDownload,
             dl::defaultSettings().connectionsPerDownload);
}

TEST_CASE(categoryIsChosenByExtension)
{
    const dl::Settings settings = sampleSettings();

    CHECK_EQ(categoryName(settings, L"filme.MKV"), L"Vídeo");
    CHECK_EQ(categoryName(settings, L"parte.r01"), L"Compactados");
    CHECK(!dl::categoryFor(settings, L"nota.txt").has_value());
    CHECK(!dl::categoryFor(settings, L"sem-extensao").has_value());
    CHECK_EQ(dl::directoryFor(settings, L"Vídeo"), L"D:\\Videos");
    CHECK_EQ(dl::directoryFor(settings, L"Inexistente"), settings.defaultDirectory);
}

TEST_CASE(capturedTypesUseWildcards)
{
    const dl::Settings settings = sampleSettings();

    CHECK(dl::isCapturedType(settings, L"setup.EXE"));
    CHECK(dl::isCapturedType(settings, L"x.r05"));
    CHECK(!dl::isCapturedType(settings, L"pagina.html"));
}

TEST_CASE(hostPatternsDoNotOvermatch)
{
    CHECK(dl::hostMatches(L"a.ignorado.com", L"*.ignorado.com"));
    CHECK(dl::hostMatches(L"exato.com", L"exato.com"));
    CHECK(!dl::hostMatches(L"naoexato.com", L"exato.com"));
    CHECK(!dl::hostMatches(L"ignorado.com.evil.com", L"*.ignorado.com"));
    CHECK(!dl::hostMatches(L"evilignorado.com", L"*.ignorado.com"));
}

TEST_CASE(ignoredSitesAreRespected)
{
    const dl::Settings settings = sampleSettings();

    CHECK(dl::isIgnoredSite(settings, L"https://x.ignorado.com/f.zip"));
    CHECK(dl::isIgnoredSite(settings, L"https://EXATO.com/f.zip"));
    CHECK(!dl::isIgnoredSite(settings, L"https://outro.com/f.zip"));
}

TEST_CASE(connectionsPerServer)
{
    const dl::Settings settings = sampleSettings();

    CHECK_EQ(dl::connectionsFor(settings, L"https://cdn.lento.com/f.zip"), 2);
    CHECK_EQ(dl::connectionsFor(settings, L"https://rapido.com/f.zip"), 8);
}

TEST_CASE(loginOnlyForItsSiteAndPath)
{
    const dl::Settings settings = sampleSettings();

    CHECK(dl::loginFor(settings, L"https://arquivos.com/privado/f.zip").has_value());
    CHECK(!dl::loginFor(settings, L"https://arquivos.com/publico/f.zip").has_value());
    CHECK(!dl::loginFor(settings, L"https://arquivos.com.evil.com/privado/f.zip").has_value());
    CHECK(!dl::loginFor(settings, L"https://outro.com/privado/f.zip").has_value());
}

TEST_CASE(perDownloadSpeedLimitIsSaved)
{
    const TempFolder folder;
    uint64_t id = 0;
    {
        dl::DownloadManager manager(folder.path(), [](uint64_t, const dl::DownloadProgress&) {});
        manager.load();
        dl::NewDownload download;
        download.url = L"http://127.0.0.1:9/limitado.zip";
        download.directory = folder.path();
        download.fileName = L"limitado.zip";
        download.startNow = false;
        id = manager.add(download);
        manager.setSpeedLimit(id, 256 * KILOBYTE);
    }

    dl::DownloadManager reopened(folder.path(), [](uint64_t, const dl::DownloadProgress&) {});
    reopened.load();
    const std::optional<dl::DownloadEntry> entry = reopened.entry(id);

    CHECK(entry.has_value());

    if (!entry) {
        return;
    }

    CHECK_EQ(entry->request.speedLimit, 256 * KILOBYTE);
}

TEST_CASE(progressWindowSettingRoundTrip)
{
    const TempFolder folder;
    dl::Settings settings = dl::defaultSettings();

    CHECK(settings.showProgressWindow);
    settings.showProgressWindow = false;
    dl::saveSettings(folder.file(L"settings.txt"), settings);
    CHECK(!dl::loadSettings(folder.file(L"settings.txt")).showProgressWindow);
}

TEST_CASE(browserLinksRoundTrip)
{
    const TempFolder folder;
    dl::Settings settings = dl::defaultSettings();

    CHECK(settings.browserLinks.empty());
    settings.browserLinks = {L"https://site.com/get?a=download", L"https://outro.com/f.exe"};
    dl::saveSettings(folder.file(L"settings.txt"), settings);
    CHECK(dl::loadSettings(folder.file(L"settings.txt")).browserLinks == settings.browserLinks);
}

TEST_CASE(wordListsRoundTrip)
{
    CHECK_EQ(dl::joinWords(dl::splitWords(L"  zip   rar\t7z ")), L"zip rar 7z");
    CHECK(dl::splitWords(L"   ").empty());
}
