#include "pch.h"

#include "SettingsWindow.h"

#include <array>
#include <cmath>
#include <format>

#include "Dialogs.h"
#include "ExternalTool.h"
#include "Localization.h"
#include "Sounds.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 980;
constexpr int WINDOW_HEIGHT = 720;
constexpr std::wstring_view PAGE_PREFIX = L"Page";
constexpr std::wstring_view FIRST_PAGE = L"General";
constexpr uint64_t BYTES_PER_KILOBYTE = 1024;

constexpr std::array<std::wstring_view, 9> PAGES = {L"General", L"Types", L"Save",   L"Downloads", L"Connection",
                                                    L"Logins",  L"Proxy", L"Sounds", L"Appearance"};

std::vector<std::pair<std::wstring, int>> keyOptions()
{
    return {{dl::tr("settings.keyNone"), dl::KEY_NONE},
            {L"Alt", dl::KEY_ALT},
            {L"Ctrl", dl::KEY_CTRL},
            {L"Shift", dl::KEY_SHIFT},
            {L"Alt + Shift", dl::KEY_ALT | dl::KEY_SHIFT},
            {L"Ctrl + Alt", dl::KEY_CTRL | dl::KEY_ALT},
            {L"Ctrl + Shift", dl::KEY_CTRL | dl::KEY_SHIFT}};
}

// "Same as Windows (English)" first, then each built-in language in its own name.
std::vector<std::pair<std::wstring, std::wstring>> languageOptions()
{
    const std::vector<dl::LanguageInfo> languages = dl::availableLanguages();
    const std::wstring system = dl::systemLanguage();
    std::wstring systemName = system;

    for (const dl::LanguageInfo& language : languages) {
        if (language.tag == system) {
            systemName = language.name;
        }
    }

    std::vector<std::pair<std::wstring, std::wstring>> options = {
        {dl::trf("settings.languageSystem", systemName), L""}};

    for (const dl::LanguageInfo& language : languages) {
        options.emplace_back(language.name, language.tag);
    }

    return options;
}

std::wstring textOf(const controls::TextBox& box)
{
    return dl::trim(std::wstring(box.Text()));
}

int numberOf(const controls::NumberBox& box, int fallback)
{
    const double value = box.Value();

    if (std::isnan(value)) {
        return fallback;
    }

    return static_cast<int>(std::lround(value));
}

xaml::Visibility visibleWhen(bool visible)
{
    if (visible) {
        return xaml::Visibility::Visible;
    }

    return xaml::Visibility::Collapsed;
}

std::wstring serverLabel(const dl::ServerConnections& server)
{
    return std::format(L"{}  ·  {}", server.host, server.connections);
}

std::wstring loginLabel(const dl::SiteLogin& login)
{
    return std::format(L"{}  ·  {}", login.site, login.user);
}

// Says where each tool was found, or how to install it.
std::wstring toolLine(dl::Tool tool, std::wstring_view name, const std::wstring& configured)
{
    const std::wstring found = dl::findTool(tool, configured);

    if (found.empty()) {
        return dl::trf("settings.toolMissing", name, dl::installCommand(tool));
    }

    return dl::trf("settings.toolFound", name, found);
}

std::wstring videoToolsHint(const dl::Settings& settings)
{
    return toolLine(dl::Tool::Ffmpeg, L"FFmpeg", settings.ffmpegPath) + L"\n" +
           toolLine(dl::Tool::YtDlp, L"yt-dlp", settings.ytDlpPath);
}

} // namespace

SettingsWindow::SettingsWindow(HICON icon, const dl::Settings& settings, Callbacks callbacks)
    : m_original(settings),
      m_draft(settings),
      m_callbacks(std::move(callbacks)),
      m_shell(WindowShellOptions{.xamlResource = IDR_SETTINGS_WINDOW_XAML,
                                 .title = dl::tr("settings.title"),
                                 .titleBarElement = L"SettingsTitleBar",
                                 .width = WINDOW_WIDTH,
                                 .height = WINDOW_HEIGHT,
                                 .dialog = false},
              icon, settings)
{
    bindNavigation();
    bindChoices();
    bindLists();
    bindButtons();
    bindAppearance();
    // Closed without saving: the appearance goes back to how it was before the preview.
    m_shell.onDismissed([this] {
        if (!m_saved) {
            m_callbacks.preview(m_original);
        }
    });
}

void SettingsWindow::open(const dl::Settings& current, const std::shared_ptr<PerfTrace>& trace)
{
    if (m_shell.isVisible()) {
        m_shell.present(trace);
        return;
    }

    m_original = current;
    m_draft = current;
    m_saved = false;
    load(m_draft);
    element<controls::NavigationView>(L"SettingsNav")
        .SelectedItem(element<controls::NavigationView>(L"SettingsNav").MenuItems().GetAt(0));
    showPage(std::wstring(FIRST_PAGE));
    perfMark(trace, L"data filled in");
    m_shell.present(trace);
}

void SettingsWindow::prewarm()
{
    load(m_draft);
    m_shell.prewarm();
}

bool SettingsWindow::isOpen() const
{
    return m_shell.isVisible();
}

void SettingsWindow::setUpdateStatus(const std::wstring& version, const std::wstring& status, bool canCheck)
{
    element<controls::TextBlock>(L"VersionText").Text(dl::trf("update.currentVersion", version));
    element<controls::TextBlock>(L"UpdateStatusText").Text(status);
    element<controls::Button>(L"CheckUpdatesNow").IsEnabled(canCheck);
}

template <typename Element>
Element SettingsWindow::element(std::wstring_view name) const
{
    return m_shell.element<Element>(name);
}

void SettingsWindow::bindNavigation()
{
    element<controls::NavigationView>(L"SettingsNav")
        .SelectionChanged([this](auto&&, const controls::NavigationViewSelectionChangedEventArgs& args) {
            const auto item = args.SelectedItem().try_as<controls::NavigationViewItem>();

            if (!item) {
                return;
            }

            showPage(std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag())));
        });
}

void SettingsWindow::bindChoices()
{
    m_language = Choice<std::wstring>(element<controls::ComboBox>(L"LanguageBox"), languageOptions());
    m_preventKeys = Choice<int>(element<controls::ComboBox>(L"PreventKeysBox"), keyOptions());
    m_forceKeys = Choice<int>(element<controls::ComboBox>(L"ForceKeysBox"), keyOptions());
    m_duplicates = Choice<dl::DuplicatePolicy>(element<controls::ComboBox>(L"DuplicateBox"),
                                               {{dl::tr("settings.dup.ask"), dl::DuplicatePolicy::Ask},
                                                {dl::tr("settings.dup.rename"), dl::DuplicatePolicy::Rename},
                                                {dl::tr("duplicate.overwrite"), dl::DuplicatePolicy::Overwrite},
                                                {dl::tr("settings.dup.show"), dl::DuplicatePolicy::ShowExisting}});
    m_proxyMode = Choice<dl::ProxyMode>(element<controls::ComboBox>(L"ProxyModeBox"),
                                        {{dl::tr("settings.proxy.system"), dl::ProxyMode::System},
                                         {dl::tr("settings.proxy.none"), dl::ProxyMode::None},
                                         {dl::tr("settings.proxy.http"), dl::ProxyMode::Http},
                                         {dl::tr("settings.proxy.socks"), dl::ProxyMode::Socks}});
    m_theme = Choice<dl::AppTheme>(element<controls::ComboBox>(L"ThemeBox"),
                                   {{dl::tr("settings.theme.system"), dl::AppTheme::System},
                                    {dl::tr("settings.theme.light"), dl::AppTheme::Light},
                                    {dl::tr("settings.theme.dark"), dl::AppTheme::Dark}});
    m_proxyMode.box().SelectionChanged([this](auto&&, auto&&) {
        const dl::ProxyMode mode = m_proxyMode.get();
        element<xaml::UIElement>(L"ProxyAddressPanel")
            .Visibility(visibleWhen(mode == dl::ProxyMode::Http || mode == dl::ProxyMode::Socks));
    });
}

void SettingsWindow::bindLists()
{
    m_categories = std::make_unique<ListEditor>(
        element<controls::ListView>(L"CategoryEditorList"), element<controls::Button>(L"CategoryAdd"),
        element<controls::Button>(L"CategoryRemove"),
        ListEditor::Callbacks{
            .count = [this] { return m_draft.categories.size(); },
            .label = [this](size_t i) { return m_draft.categories.at(i).name; },
            .add =
                [this] {
                    m_draft.categories.push_back(dl::Category{.name = dl::tr("settings.newCategoryName"),
                                                              .extensions = {},
                                                              .directory = m_draft.defaultDirectory});
                },
            .remove =
                [this](size_t i) { m_draft.categories.erase(m_draft.categories.begin() + static_cast<ptrdiff_t>(i)); },
            .selected = [this](std::optional<size_t> i) { loadCategoryForm(i); }});
    m_servers = std::make_unique<ListEditor>(
        element<controls::ListView>(L"ServerList"), element<controls::Button>(L"ServerAdd"),
        element<controls::Button>(L"ServerRemove"),
        ListEditor::Callbacks{.count = [this] { return m_draft.serverConnections.size(); },
                              .label = [this](size_t i) { return serverLabel(m_draft.serverConnections.at(i)); },
                              .add =
                                  [this] {
                                      m_draft.serverConnections.push_back(dl::ServerConnections{
                                          .host = dl::tr("settings.newServerHost"), .connections = 2});
                                  },
                              .remove =
                                  [this](size_t i) {
                                      m_draft.serverConnections.erase(m_draft.serverConnections.begin() +
                                                                      static_cast<ptrdiff_t>(i));
                                  },
                              .selected = [this](std::optional<size_t> i) { loadServerForm(i); }});
    m_logins = std::make_unique<ListEditor>(
        element<controls::ListView>(L"LoginList"), element<controls::Button>(L"LoginAdd"),
        element<controls::Button>(L"LoginRemove"),
        ListEditor::Callbacks{
            .count = [this] { return m_draft.logins.size(); },
            .label = [this](size_t i) { return loginLabel(m_draft.logins.at(i)); },
            .add =
                [this] {
                    m_draft.logins.push_back(
                        dl::SiteLogin{.site = dl::tr("settings.newSite"), .user = L"", .password = L""});
                },
            .remove = [this](size_t i) { m_draft.logins.erase(m_draft.logins.begin() + static_cast<ptrdiff_t>(i)); },
            .selected = [this](std::optional<size_t> i) { loadLoginForm(i); }});

    // The form next to it writes back into the selected item.
    const auto onCategoryEdit = [this](auto&&, auto&&) {
        const std::optional<size_t> index = m_categories->selected();

        if (m_loading || !index) {
            return;
        }

        dl::Category& category = m_draft.categories.at(*index);
        category.name = textOf(element<controls::TextBox>(L"CategoryNameBox"));
        category.extensions = dl::splitWords(dl::toLower(textOf(element<controls::TextBox>(L"CategoryTypesBox"))));
        category.directory = textOf(element<controls::TextBox>(L"CategoryFolderBox"));
        m_categories->refreshLabel(*index);
    };

    element<controls::TextBox>(L"CategoryNameBox").TextChanged(onCategoryEdit);
    element<controls::TextBox>(L"CategoryTypesBox").TextChanged(onCategoryEdit);
    element<controls::TextBox>(L"CategoryFolderBox").TextChanged(onCategoryEdit);

    const auto onServerEdit = [this](auto&&, auto&&) {
        const std::optional<size_t> index = m_servers->selected();

        if (m_loading || !index) {
            return;
        }

        dl::ServerConnections& server = m_draft.serverConnections.at(*index);
        server.host = dl::toLower(textOf(element<controls::TextBox>(L"ServerHostBox")));
        server.connections = numberOf(element<controls::NumberBox>(L"ServerCountBox"), server.connections);
        m_servers->refreshLabel(*index);
    };

    element<controls::TextBox>(L"ServerHostBox").TextChanged(onServerEdit);
    element<controls::NumberBox>(L"ServerCountBox").ValueChanged(onServerEdit);

    const auto onLoginEdit = [this](auto&&, auto&&) {
        const std::optional<size_t> index = m_logins->selected();

        if (m_loading || !index) {
            return;
        }

        dl::SiteLogin& login = m_draft.logins.at(*index);
        login.site = dl::toLower(textOf(element<controls::TextBox>(L"LoginSiteBox")));
        login.user = textOf(element<controls::TextBox>(L"LoginUserBox"));
        login.password = std::wstring(element<controls::PasswordBox>(L"LoginPasswordBox").Password());
        m_logins->refreshLabel(*index);
    };

    element<controls::TextBox>(L"LoginSiteBox").TextChanged(onLoginEdit);
    element<controls::TextBox>(L"LoginUserBox").TextChanged(onLoginEdit);
    element<controls::PasswordBox>(L"LoginPasswordBox").PasswordChanged(onLoginEdit);
}

void SettingsWindow::bindButtons()
{
    const dl::Settings defaults = dl::defaultSettings();
    // Shared pointers: copying the click handlers inside WinRT can then never throw.
    const auto defaultTypes = std::make_shared<const winrt::hstring>(dl::joinWords(defaults.captureExtensions));
    const auto defaultSites = std::make_shared<const winrt::hstring>(dl::joinWords(defaults.ignoredSites));
    element<controls::Button>(L"CaptureTypesDefault").Click([this, defaultTypes](auto&&, auto&&) {
        element<controls::TextBox>(L"CaptureTypesBox").Text(*defaultTypes);
    });

    element<controls::Button>(L"IgnoredSitesDefault").Click([this, defaultSites](auto&&, auto&&) {
        element<controls::TextBox>(L"IgnoredSitesBox").Text(*defaultSites);
    });

    element<controls::Button>(L"GeneralFolderBrowse").Click([this](auto&&, auto&&) {
        browseFolder(element<controls::TextBox>(L"GeneralFolderBox"));
    });

    element<controls::Button>(L"CategoryFolderBrowse").Click([this](auto&&, auto&&) {
        browseFolder(element<controls::TextBox>(L"CategoryFolderBox"));
    });

    element<controls::Button>(L"TempFolderBrowse").Click([this](auto&&, auto&&) {
        browseFolder(element<controls::TextBox>(L"TempFolderBox"));
    });

    element<controls::Button>(L"CompletedSoundBrowse").Click([this](auto&&, auto&&) {
        browseSound(element<controls::TextBox>(L"CompletedSoundBox"));
    });

    element<controls::Button>(L"FailedSoundBrowse").Click([this](auto&&, auto&&) {
        browseSound(element<controls::TextBox>(L"FailedSoundBox"));
    });

    element<controls::Button>(L"CompletedSoundTest").Click([this](auto&&, auto&&) {
        playSoundFile(textOf(element<controls::TextBox>(L"CompletedSoundBox")), SoundEvent::Completed);
    });

    element<controls::Button>(L"FailedSoundTest").Click([this](auto&&, auto&&) {
        playSoundFile(textOf(element<controls::TextBox>(L"FailedSoundBox")), SoundEvent::Failed);
    });

    element<controls::Button>(L"SettingsDefaults").Click([this](auto&&, auto&&) {
        // Logins belong to the user: restoring defaults does not delete saved passwords.
        dl::Settings defaults = dl::defaultSettings();
        defaults.logins = m_draft.logins;
        m_draft = defaults;
        load(m_draft);
        previewAppearance();
    });

    element<controls::Button>(L"SettingsSave").Click([this](auto&&, auto&&) {
        m_saved = true;
        m_callbacks.save(read());
        m_shell.dismiss();
    });

    element<controls::Button>(L"SettingsCancel").Click([this](auto&&, auto&&) { m_shell.dismiss(); });
    element<controls::Button>(L"CheckUpdatesNow").Click([this](auto&&, auto&&) {
        element<controls::TextBlock>(L"UpdateStatusText").Text(dl::tr("update.checking"));
        m_callbacks.checkUpdates();
    });
}

void SettingsWindow::bindAppearance()
{
    m_theme.box().SelectionChanged([this](auto&&, auto&&) { previewAppearance(); });
    element<controls::ToggleSwitch>(L"AcrylicSwitch").Toggled([this](auto&&, auto&&) { previewAppearance(); });
    element<controls::ToggleSwitch>(L"GlassInactiveSwitch").Toggled([this](auto&&, auto&&) { previewAppearance(); });
    element<controls::Slider>(L"OpacitySlider").ValueChanged([this](auto&&, auto&&) { previewAppearance(); });
}

void SettingsWindow::load(const dl::Settings& settings)
{
    m_loading = true;
    element<controls::ToggleSwitch>(L"StartWithWindowsSwitch").IsOn(settings.startWithWindows);
    element<controls::ToggleSwitch>(L"ClipboardSwitch").IsOn(settings.watchClipboard);
    element<controls::ToggleSwitch>(L"CheckUpdatesSwitch").IsOn(settings.checkUpdates);
    m_language.set(settings.language);
    m_preventKeys.set(settings.preventCaptureKeys);
    m_forceKeys.set(settings.forceCaptureKeys);
    element<controls::ToggleSwitch>(L"CaptureMenuSwitch").IsOn(settings.captureContextMenu);
    element<controls::TextBox>(L"CaptureTypesBox").Text(dl::joinWords(settings.captureExtensions));
    element<controls::TextBox>(L"IgnoredSitesBox").Text(dl::joinWords(settings.ignoredSites));
    element<controls::TextBox>(L"BrowserLinksBox").Text(dl::joinWords(settings.browserLinks));
    element<controls::TextBox>(L"GeneralFolderBox").Text(settings.defaultDirectory);
    element<controls::TextBox>(L"TempFolderBox").Text(settings.tempDirectory);
    element<controls::CheckBox>(L"ServerTimeCheck").IsChecked(settings.useServerTime);
    element<controls::ToggleSwitch>(L"CompletedWindowSwitch").IsOn(settings.showCompletedWindow);
    element<controls::ToggleSwitch>(L"ProgressWindowSwitch").IsOn(settings.showProgressWindow);
    m_duplicates.set(settings.duplicates);
    element<controls::TextBox>(L"UserAgentBox").Text(settings.manualUserAgent);
    element<controls::TextBox>(L"FfmpegPathBox").Text(settings.ffmpegPath);
    element<controls::TextBox>(L"YtDlpPathBox").Text(settings.ytDlpPath);
    element<controls::TextBlock>(L"VideoToolsHint").Text(videoToolsHint(settings));
    element<controls::NumberBox>(L"MaxConcurrentBox").Value(settings.maxConcurrent);
    const uint64_t limitKilobytes = settings.speedLimitBytes / BYTES_PER_KILOBYTE;
    element<controls::NumberBox>(L"SpeedLimitBox").Value(static_cast<double>(limitKilobytes));
    element<controls::NumberBox>(L"RetryAttemptsBox").Value(settings.retryAttempts);
    element<controls::NumberBox>(L"RetrySecondsBox").Value(settings.retrySeconds);
    element<controls::NumberBox>(L"ConnectionsBox").Value(settings.connectionsPerDownload);
    element<controls::ToggleSwitch>(L"QuotaSwitch").IsOn(settings.quotaEnabled);
    element<controls::NumberBox>(L"QuotaMbBox").Value(static_cast<double>(settings.quotaMegabytes));
    element<controls::NumberBox>(L"QuotaHoursBox").Value(settings.quotaHours);
    m_proxyMode.set(settings.proxyMode);
    element<controls::TextBox>(L"ProxyHostBox").Text(settings.proxyHost);
    element<controls::NumberBox>(L"ProxyPortBox").Value(settings.proxyPort);
    element<controls::ToggleSwitch>(L"SoundsSwitch").IsOn(settings.playSounds);
    element<controls::TextBox>(L"CompletedSoundBox").Text(settings.completedSound);
    element<controls::TextBox>(L"FailedSoundBox").Text(settings.failedSound);
    m_theme.set(settings.theme);
    element<controls::ToggleSwitch>(L"AcrylicSwitch").IsOn(settings.acrylicEnabled);
    element<controls::Slider>(L"OpacitySlider").Value(settings.backgroundOpacity);
    element<controls::ToggleSwitch>(L"GlassInactiveSwitch").IsOn(settings.glassWhenInactive);
    m_loading = false;
    m_categories->reload();
    m_servers->reload();
    m_logins->reload();
    previewAppearance();
}

dl::Settings SettingsWindow::read() const
{
    dl::Settings settings = m_draft;
    settings.startWithWindows = element<controls::ToggleSwitch>(L"StartWithWindowsSwitch").IsOn();
    settings.watchClipboard = element<controls::ToggleSwitch>(L"ClipboardSwitch").IsOn();
    settings.checkUpdates = element<controls::ToggleSwitch>(L"CheckUpdatesSwitch").IsOn();
    settings.language = m_language.get();
    settings.preventCaptureKeys = m_preventKeys.get();
    settings.forceCaptureKeys = m_forceKeys.get();
    settings.captureContextMenu = element<controls::ToggleSwitch>(L"CaptureMenuSwitch").IsOn();
    settings.captureExtensions = dl::splitWords(textOf(element<controls::TextBox>(L"CaptureTypesBox")));
    settings.ignoredSites = dl::splitWords(dl::toLower(textOf(element<controls::TextBox>(L"IgnoredSitesBox"))));
    // Links keep their case: the query part of a link can depend on it.
    settings.browserLinks = dl::splitWords(textOf(element<controls::TextBox>(L"BrowserLinksBox")));
    settings.defaultDirectory = textOf(element<controls::TextBox>(L"GeneralFolderBox"));
    settings.tempDirectory = textOf(element<controls::TextBox>(L"TempFolderBox"));
    settings.useServerTime = element<controls::CheckBox>(L"ServerTimeCheck").IsChecked().Value();
    settings.showCompletedWindow = element<controls::ToggleSwitch>(L"CompletedWindowSwitch").IsOn();
    settings.showProgressWindow = element<controls::ToggleSwitch>(L"ProgressWindowSwitch").IsOn();
    settings.duplicates = m_duplicates.get();
    settings.manualUserAgent = textOf(element<controls::TextBox>(L"UserAgentBox"));
    settings.ffmpegPath = dl::trim(textOf(element<controls::TextBox>(L"FfmpegPathBox")));
    settings.ytDlpPath = dl::trim(textOf(element<controls::TextBox>(L"YtDlpPathBox")));
    settings.maxConcurrent = numberOf(element<controls::NumberBox>(L"MaxConcurrentBox"), settings.maxConcurrent);
    settings.speedLimitBytes =
        static_cast<uint64_t>(std::max(0, numberOf(element<controls::NumberBox>(L"SpeedLimitBox"), 0))) *
        BYTES_PER_KILOBYTE;
    settings.retryAttempts = numberOf(element<controls::NumberBox>(L"RetryAttemptsBox"), settings.retryAttempts);
    settings.retrySeconds = numberOf(element<controls::NumberBox>(L"RetrySecondsBox"), settings.retrySeconds);
    settings.connectionsPerDownload =
        numberOf(element<controls::NumberBox>(L"ConnectionsBox"), settings.connectionsPerDownload);
    settings.quotaEnabled = element<controls::ToggleSwitch>(L"QuotaSwitch").IsOn();
    settings.quotaMegabytes =
        static_cast<uint64_t>(std::max(1, numberOf(element<controls::NumberBox>(L"QuotaMbBox"), 1)));
    settings.quotaHours = numberOf(element<controls::NumberBox>(L"QuotaHoursBox"), settings.quotaHours);
    settings.proxyMode = m_proxyMode.get();
    settings.proxyHost = textOf(element<controls::TextBox>(L"ProxyHostBox"));
    settings.proxyPort = numberOf(element<controls::NumberBox>(L"ProxyPortBox"), settings.proxyPort);
    settings.playSounds = element<controls::ToggleSwitch>(L"SoundsSwitch").IsOn();
    settings.completedSound = textOf(element<controls::TextBox>(L"CompletedSoundBox"));
    settings.failedSound = textOf(element<controls::TextBox>(L"FailedSoundBox"));
    settings.theme = m_theme.get();
    settings.acrylicEnabled = element<controls::ToggleSwitch>(L"AcrylicSwitch").IsOn();
    settings.backgroundOpacity = static_cast<int>(std::lround(element<controls::Slider>(L"OpacitySlider").Value()));
    settings.glassWhenInactive = element<controls::ToggleSwitch>(L"GlassInactiveSwitch").IsOn();

    return settings;
}

void SettingsWindow::showPage(const std::wstring& tag)
{
    for (const std::wstring_view page : PAGES) {
        element<xaml::UIElement>(std::wstring(PAGE_PREFIX) + std::wstring(page)).Visibility(visibleWhen(page == tag));
    }
}

void SettingsWindow::loadCategoryForm(std::optional<size_t> index)
{
    element<xaml::Controls::Control>(L"CategoryNameBox").IsEnabled(index.has_value());
    element<xaml::Controls::Control>(L"CategoryTypesBox").IsEnabled(index.has_value());
    element<xaml::Controls::Control>(L"CategoryFolderBox").IsEnabled(index.has_value());

    if (!index) {
        return;
    }

    const dl::Category& category = m_draft.categories.at(*index);
    m_loading = true;
    element<controls::TextBox>(L"CategoryNameBox").Text(category.name);
    element<controls::TextBox>(L"CategoryTypesBox").Text(dl::joinWords(category.extensions));
    element<controls::TextBox>(L"CategoryFolderBox").Text(category.directory);
    m_loading = false;
}

void SettingsWindow::loadServerForm(std::optional<size_t> index)
{
    element<xaml::Controls::Control>(L"ServerHostBox").IsEnabled(index.has_value());
    element<xaml::Controls::Control>(L"ServerCountBox").IsEnabled(index.has_value());

    if (!index) {
        return;
    }

    m_loading = true;
    element<controls::TextBox>(L"ServerHostBox").Text(m_draft.serverConnections.at(*index).host);
    element<controls::NumberBox>(L"ServerCountBox").Value(m_draft.serverConnections.at(*index).connections);
    m_loading = false;
}

void SettingsWindow::loadLoginForm(std::optional<size_t> index)
{
    element<xaml::Controls::Control>(L"LoginSiteBox").IsEnabled(index.has_value());
    element<xaml::Controls::Control>(L"LoginUserBox").IsEnabled(index.has_value());
    element<xaml::Controls::Control>(L"LoginPasswordBox").IsEnabled(index.has_value());

    if (!index) {
        return;
    }

    m_loading = true;
    element<controls::TextBox>(L"LoginSiteBox").Text(m_draft.logins.at(*index).site);
    element<controls::TextBox>(L"LoginUserBox").Text(m_draft.logins.at(*index).user);
    element<controls::PasswordBox>(L"LoginPasswordBox").Password(m_draft.logins.at(*index).password);
    m_loading = false;
}

void SettingsWindow::previewAppearance()
{
    if (m_loading) {
        return;
    }

    const dl::Settings settings = read();
    element<controls::TextBlock>(L"OpacityValue").Text(std::format(L"{}%", settings.backgroundOpacity));
    element<xaml::Controls::Control>(L"OpacitySlider").IsEnabled(settings.acrylicEnabled);
    m_shell.applyAppearance(settings);
    m_callbacks.preview(settings);
}

void SettingsWindow::browseFolder(const controls::TextBox& box)
{
    const std::optional<std::wstring> folder = pickFolder(windowHandle(m_shell.window()), textOf(box));

    if (folder) {
        box.Text(*folder);
    }
}

void SettingsWindow::browseSound(const controls::TextBox& box)
{
    const std::optional<std::wstring> file =
        pickOpenFile(windowHandle(m_shell.window()), textOf(box), dl::tr("settings.soundFilter").c_str(), L"*.wav");

    if (file) {
        box.Text(*file);
    }
}

} // namespace Downloader
