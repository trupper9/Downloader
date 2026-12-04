#include "pch.h"

#include "SettingsWindow.h"

#include "Dialogs.h"
#include "Sounds.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

#include <array>
#include <cmath>
#include <format>

namespace Downloader {

namespace {

namespace Xaml = winrt::Microsoft::UI::Xaml;
namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 980;
constexpr int WINDOW_HEIGHT = 720;
constexpr std::wstring_view WINDOW_TITLE = L"Opções do Downloader";
constexpr std::wstring_view PAGE_PREFIX = L"Page";
constexpr std::wstring_view FIRST_PAGE = L"General";
constexpr uint64_t BYTES_PER_KILOBYTE = 1024;
constexpr std::wstring_view NEW_CATEGORY = L"Nova categoria";
constexpr std::wstring_view NEW_SERVER = L"servidor.exemplo.com";
constexpr std::wstring_view NEW_SITE = L"site.exemplo.com";

constexpr std::array<std::wstring_view, 9> PAGES = {L"General", L"Types", L"Save", L"Downloads", L"Connection",
                                                    L"Logins", L"Proxy", L"Sounds", L"Appearance"};

std::vector<std::pair<std::wstring, int>> keyOptions()
{
    return {{L"Nenhuma", dl::KEY_NONE},
            {L"Alt", dl::KEY_ALT},
            {L"Ctrl", dl::KEY_CTRL},
            {L"Shift", dl::KEY_SHIFT},
            {L"Alt + Shift", dl::KEY_ALT | dl::KEY_SHIFT},
            {L"Ctrl + Alt", dl::KEY_CTRL | dl::KEY_ALT},
            {L"Ctrl + Shift", dl::KEY_CTRL | dl::KEY_SHIFT}};
}

std::wstring textOf(const Controls::TextBox& box)
{
    return dl::trim(std::wstring(box.Text()));
}

int numberOf(const Controls::NumberBox& box, int fallback)
{
    const double value = box.Value();
    if (std::isnan(value)) {
        return fallback;
    }
    return static_cast<int>(std::lround(value));
}

Xaml::Visibility visibleWhen(bool visible)
{
    if (visible) {
        return Xaml::Visibility::Visible;
    }
    return Xaml::Visibility::Collapsed;
}

std::wstring serverLabel(const dl::ServerConnections& server)
{
    return std::format(L"{}  ·  {}", server.host, server.connections);
}

std::wstring loginLabel(const dl::SiteLogin& login)
{
    return std::format(L"{}  ·  {}", login.site, login.user);
}

}  // namespace

SettingsWindow::SettingsWindow(HICON icon, const dl::Settings& settings, Callbacks callbacks)
    : m_original(settings), m_draft(settings), m_callbacks(std::move(callbacks)),
      m_shell(WindowShellOptions{IDR_SETTINGS_WINDOW_XAML, std::wstring(WINDOW_TITLE), L"SettingsTitleBar", WINDOW_WIDTH,
                                 WINDOW_HEIGHT, false},
              icon, settings)
{
    bindNavigation();
    bindChoices();
    bindLists();
    bindButtons();
    bindAppearance();
    // Fechou sem salvar: a aparência volta a ser a de antes da prévia.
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
    element<Controls::NavigationView>(L"SettingsNav").SelectedItem(
        element<Controls::NavigationView>(L"SettingsNav").MenuItems().GetAt(0));
    showPage(std::wstring(FIRST_PAGE));
    perfMark(trace, L"dados preenchidos");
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
    element<Controls::TextBlock>(L"VersionText").Text(L"Versão atual: " + version);
    element<Controls::TextBlock>(L"UpdateStatusText").Text(status);
    element<Controls::Button>(L"CheckUpdatesNow").IsEnabled(canCheck);
}

template <typename Element>
Element SettingsWindow::element(std::wstring_view name) const
{
    return m_shell.element<Element>(name);
}

void SettingsWindow::bindNavigation()
{
    element<Controls::NavigationView>(L"SettingsNav").SelectionChanged([this](auto&&, const Controls::NavigationViewSelectionChangedEventArgs& args) {
        const auto item = args.SelectedItem().try_as<Controls::NavigationViewItem>();
        if (!item) {
            return;
        }
        showPage(std::wstring(winrt::unbox_value<winrt::hstring>(item.Tag())));
    });
}

void SettingsWindow::bindChoices()
{
    m_preventKeys = Choice<int>(element<Controls::ComboBox>(L"PreventKeysBox"), keyOptions());
    m_forceKeys = Choice<int>(element<Controls::ComboBox>(L"ForceKeysBox"), keyOptions());
    m_duplicates = Choice<dl::DuplicatePolicy>(element<Controls::ComboBox>(L"DuplicateBox"),
                                               {{L"Mostrar uma janela e perguntar o que fazer", dl::DuplicatePolicy::Ask},
                                                {L"Adicionar de novo e numerar o arquivo", dl::DuplicatePolicy::Rename},
                                                {L"Adicionar de novo e sobrepor o arquivo existente", dl::DuplicatePolicy::Overwrite},
                                                {L"Mostrar o concluído, ou então retomá-lo", dl::DuplicatePolicy::ShowExisting}});
    m_proxyMode = Choice<dl::ProxyMode>(element<Controls::ComboBox>(L"ProxyModeBox"),
                                        {{L"Usar o proxy do Windows", dl::ProxyMode::System},
                                         {L"Conexão direta (sem proxy)", dl::ProxyMode::None},
                                         {L"Proxy HTTP", dl::ProxyMode::Http},
                                         {L"Proxy SOCKS", dl::ProxyMode::Socks}});
    m_theme = Choice<dl::AppTheme>(element<Controls::ComboBox>(L"ThemeBox"),
                                   {{L"Do sistema", dl::AppTheme::System},
                                    {L"Claro", dl::AppTheme::Light},
                                    {L"Escuro", dl::AppTheme::Dark}});
    m_proxyMode.box().SelectionChanged([this](auto&&, auto&&) {
        const dl::ProxyMode mode = m_proxyMode.get();
        element<Xaml::UIElement>(L"ProxyAddressPanel")
            .Visibility(visibleWhen(mode == dl::ProxyMode::Http || mode == dl::ProxyMode::Socks));
    });
}

void SettingsWindow::bindLists()
{
    m_categories = std::make_unique<ListEditor>(
        element<Controls::ListView>(L"CategoryEditorList"), element<Controls::Button>(L"CategoryAdd"),
        element<Controls::Button>(L"CategoryRemove"),
        ListEditor::Callbacks{[this] { return m_draft.categories.size(); },
         [this](size_t i) { return m_draft.categories[i].name; },
         [this] {
             m_draft.categories.push_back(dl::Category{std::wstring(NEW_CATEGORY), {}, m_draft.defaultDirectory});
         },
         [this](size_t i) { m_draft.categories.erase(m_draft.categories.begin() + static_cast<ptrdiff_t>(i)); },
         [this](std::optional<size_t> i) { loadCategoryForm(i); }});
    m_servers = std::make_unique<ListEditor>(
        element<Controls::ListView>(L"ServerList"), element<Controls::Button>(L"ServerAdd"),
        element<Controls::Button>(L"ServerRemove"),
        ListEditor::Callbacks{[this] { return m_draft.serverConnections.size(); },
         [this](size_t i) { return serverLabel(m_draft.serverConnections[i]); },
         [this] { m_draft.serverConnections.push_back(dl::ServerConnections{std::wstring(NEW_SERVER), 2}); },
         [this](size_t i) {
             m_draft.serverConnections.erase(m_draft.serverConnections.begin() + static_cast<ptrdiff_t>(i));
         },
         [this](std::optional<size_t> i) { loadServerForm(i); }});
    m_logins = std::make_unique<ListEditor>(
        element<Controls::ListView>(L"LoginList"), element<Controls::Button>(L"LoginAdd"),
        element<Controls::Button>(L"LoginRemove"),
        ListEditor::Callbacks{[this] { return m_draft.logins.size(); },
         [this](size_t i) { return loginLabel(m_draft.logins[i]); },
         [this] { m_draft.logins.push_back(dl::SiteLogin{std::wstring(NEW_SITE), L"", L""}); },
         [this](size_t i) { m_draft.logins.erase(m_draft.logins.begin() + static_cast<ptrdiff_t>(i)); },
         [this](std::optional<size_t> i) { loadLoginForm(i); }});

    // O formulário ao lado escreve de volta no item selecionado.
    const auto onCategoryEdit = [this](auto&&, auto&&) {
        const std::optional<size_t> index = m_categories->selected();
        if (m_loading || !index) {
            return;
        }
        dl::Category& category = m_draft.categories[*index];
        category.name = textOf(element<Controls::TextBox>(L"CategoryNameBox"));
        category.extensions = dl::splitWords(dl::toLower(textOf(element<Controls::TextBox>(L"CategoryTypesBox"))));
        category.directory = textOf(element<Controls::TextBox>(L"CategoryFolderBox"));
        m_categories->refreshLabel(*index);
    };
    element<Controls::TextBox>(L"CategoryNameBox").TextChanged(onCategoryEdit);
    element<Controls::TextBox>(L"CategoryTypesBox").TextChanged(onCategoryEdit);
    element<Controls::TextBox>(L"CategoryFolderBox").TextChanged(onCategoryEdit);

    const auto onServerEdit = [this](auto&&, auto&&) {
        const std::optional<size_t> index = m_servers->selected();
        if (m_loading || !index) {
            return;
        }
        dl::ServerConnections& server = m_draft.serverConnections[*index];
        server.host = dl::toLower(textOf(element<Controls::TextBox>(L"ServerHostBox")));
        server.connections = numberOf(element<Controls::NumberBox>(L"ServerCountBox"), server.connections);
        m_servers->refreshLabel(*index);
    };
    element<Controls::TextBox>(L"ServerHostBox").TextChanged(onServerEdit);
    element<Controls::NumberBox>(L"ServerCountBox").ValueChanged(onServerEdit);

    const auto onLoginEdit = [this](auto&&, auto&&) {
        const std::optional<size_t> index = m_logins->selected();
        if (m_loading || !index) {
            return;
        }
        dl::SiteLogin& login = m_draft.logins[*index];
        login.site = dl::toLower(textOf(element<Controls::TextBox>(L"LoginSiteBox")));
        login.user = textOf(element<Controls::TextBox>(L"LoginUserBox"));
        login.password = std::wstring(element<Controls::PasswordBox>(L"LoginPasswordBox").Password());
        m_logins->refreshLabel(*index);
    };
    element<Controls::TextBox>(L"LoginSiteBox").TextChanged(onLoginEdit);
    element<Controls::TextBox>(L"LoginUserBox").TextChanged(onLoginEdit);
    element<Controls::PasswordBox>(L"LoginPasswordBox").PasswordChanged(onLoginEdit);
}

void SettingsWindow::bindButtons()
{
    const dl::Settings defaults = dl::defaultSettings();
    element<Controls::Button>(L"CaptureTypesDefault").Click([this, defaults](auto&&, auto&&) {
        element<Controls::TextBox>(L"CaptureTypesBox").Text(dl::joinWords(defaults.captureExtensions));
    });
    element<Controls::Button>(L"IgnoredSitesDefault").Click([this, defaults](auto&&, auto&&) {
        element<Controls::TextBox>(L"IgnoredSitesBox").Text(dl::joinWords(defaults.ignoredSites));
    });
    element<Controls::Button>(L"GeneralFolderBrowse").Click([this](auto&&, auto&&) { browseFolder(element<Controls::TextBox>(L"GeneralFolderBox")); });
    element<Controls::Button>(L"CategoryFolderBrowse").Click([this](auto&&, auto&&) { browseFolder(element<Controls::TextBox>(L"CategoryFolderBox")); });
    element<Controls::Button>(L"TempFolderBrowse").Click([this](auto&&, auto&&) { browseFolder(element<Controls::TextBox>(L"TempFolderBox")); });
    element<Controls::Button>(L"CompletedSoundBrowse").Click([this](auto&&, auto&&) { browseSound(element<Controls::TextBox>(L"CompletedSoundBox")); });
    element<Controls::Button>(L"FailedSoundBrowse").Click([this](auto&&, auto&&) { browseSound(element<Controls::TextBox>(L"FailedSoundBox")); });
    element<Controls::Button>(L"CompletedSoundTest").Click([this](auto&&, auto&&) {
        playSoundFile(textOf(element<Controls::TextBox>(L"CompletedSoundBox")), SoundEvent::Completed);
    });
    element<Controls::Button>(L"FailedSoundTest").Click([this](auto&&, auto&&) {
        playSoundFile(textOf(element<Controls::TextBox>(L"FailedSoundBox")), SoundEvent::Failed);
    });
    element<Controls::Button>(L"SettingsDefaults").Click([this](auto&&, auto&&) {
        // Logins são do usuário: restaurar padrões não apaga senhas guardadas.
        dl::Settings defaults = dl::defaultSettings();
        defaults.logins = m_draft.logins;
        m_draft = defaults;
        load(m_draft);
        previewAppearance();
    });
    element<Controls::Button>(L"SettingsSave").Click([this](auto&&, auto&&) {
        m_saved = true;
        m_callbacks.save(read());
        m_shell.dismiss();
    });
    element<Controls::Button>(L"SettingsCancel").Click([this](auto&&, auto&&) { m_shell.dismiss(); });
    element<Controls::Button>(L"CheckUpdatesNow").Click([this](auto&&, auto&&) {
        element<Controls::TextBlock>(L"UpdateStatusText").Text(L"Procurando…");
        m_callbacks.checkUpdates();
    });
}

void SettingsWindow::bindAppearance()
{
    m_theme.box().SelectionChanged([this](auto&&, auto&&) { previewAppearance(); });
    element<Controls::ToggleSwitch>(L"AcrylicSwitch").Toggled([this](auto&&, auto&&) { previewAppearance(); });
    element<Controls::ToggleSwitch>(L"GlassInactiveSwitch").Toggled([this](auto&&, auto&&) { previewAppearance(); });
    element<Controls::Slider>(L"OpacitySlider").ValueChanged([this](auto&&, auto&&) { previewAppearance(); });
}

void SettingsWindow::load(const dl::Settings& settings)
{
    m_loading = true;
    element<Controls::ToggleSwitch>(L"StartWithWindowsSwitch").IsOn(settings.startWithWindows);
    element<Controls::ToggleSwitch>(L"ClipboardSwitch").IsOn(settings.watchClipboard);
    element<Controls::ToggleSwitch>(L"CheckUpdatesSwitch").IsOn(settings.checkUpdates);
    m_preventKeys.set(settings.preventCaptureKeys);
    m_forceKeys.set(settings.forceCaptureKeys);
    element<Controls::TextBox>(L"CaptureTypesBox").Text(dl::joinWords(settings.captureExtensions));
    element<Controls::TextBox>(L"IgnoredSitesBox").Text(dl::joinWords(settings.ignoredSites));
    element<Controls::TextBox>(L"GeneralFolderBox").Text(settings.defaultDirectory);
    element<Controls::TextBox>(L"TempFolderBox").Text(settings.tempDirectory);
    element<Controls::CheckBox>(L"ServerTimeCheck").IsChecked(settings.useServerTime);
    element<Controls::ToggleSwitch>(L"CompletedWindowSwitch").IsOn(settings.showCompletedWindow);
    m_duplicates.set(settings.duplicates);
    element<Controls::TextBox>(L"UserAgentBox").Text(settings.manualUserAgent);
    element<Controls::NumberBox>(L"MaxConcurrentBox").Value(settings.maxConcurrent);
    element<Controls::NumberBox>(L"SpeedLimitBox").Value(static_cast<double>(settings.speedLimitBytes / BYTES_PER_KILOBYTE));
    element<Controls::NumberBox>(L"RetryAttemptsBox").Value(settings.retryAttempts);
    element<Controls::NumberBox>(L"RetrySecondsBox").Value(settings.retrySeconds);
    element<Controls::NumberBox>(L"ConnectionsBox").Value(settings.connectionsPerDownload);
    element<Controls::ToggleSwitch>(L"QuotaSwitch").IsOn(settings.quotaEnabled);
    element<Controls::NumberBox>(L"QuotaMbBox").Value(static_cast<double>(settings.quotaMegabytes));
    element<Controls::NumberBox>(L"QuotaHoursBox").Value(settings.quotaHours);
    m_proxyMode.set(settings.proxyMode);
    element<Controls::TextBox>(L"ProxyHostBox").Text(settings.proxyHost);
    element<Controls::NumberBox>(L"ProxyPortBox").Value(settings.proxyPort);
    element<Controls::ToggleSwitch>(L"SoundsSwitch").IsOn(settings.playSounds);
    element<Controls::TextBox>(L"CompletedSoundBox").Text(settings.completedSound);
    element<Controls::TextBox>(L"FailedSoundBox").Text(settings.failedSound);
    m_theme.set(settings.theme);
    element<Controls::ToggleSwitch>(L"AcrylicSwitch").IsOn(settings.acrylicEnabled);
    element<Controls::Slider>(L"OpacitySlider").Value(settings.backgroundOpacity);
    element<Controls::ToggleSwitch>(L"GlassInactiveSwitch").IsOn(settings.glassWhenInactive);
    m_loading = false;
    m_categories->reload();
    m_servers->reload();
    m_logins->reload();
    previewAppearance();
}

dl::Settings SettingsWindow::read() const
{
    dl::Settings settings = m_draft;
    settings.startWithWindows = element<Controls::ToggleSwitch>(L"StartWithWindowsSwitch").IsOn();
    settings.watchClipboard = element<Controls::ToggleSwitch>(L"ClipboardSwitch").IsOn();
    settings.checkUpdates = element<Controls::ToggleSwitch>(L"CheckUpdatesSwitch").IsOn();
    settings.preventCaptureKeys = m_preventKeys.get();
    settings.forceCaptureKeys = m_forceKeys.get();
    settings.captureExtensions = dl::splitWords(textOf(element<Controls::TextBox>(L"CaptureTypesBox")));
    settings.ignoredSites = dl::splitWords(dl::toLower(textOf(element<Controls::TextBox>(L"IgnoredSitesBox"))));
    settings.defaultDirectory = textOf(element<Controls::TextBox>(L"GeneralFolderBox"));
    settings.tempDirectory = textOf(element<Controls::TextBox>(L"TempFolderBox"));
    settings.useServerTime = element<Controls::CheckBox>(L"ServerTimeCheck").IsChecked().Value();
    settings.showCompletedWindow = element<Controls::ToggleSwitch>(L"CompletedWindowSwitch").IsOn();
    settings.duplicates = m_duplicates.get();
    settings.manualUserAgent = textOf(element<Controls::TextBox>(L"UserAgentBox"));
    settings.maxConcurrent = numberOf(element<Controls::NumberBox>(L"MaxConcurrentBox"), settings.maxConcurrent);
    settings.speedLimitBytes = static_cast<uint64_t>(std::max(0, numberOf(element<Controls::NumberBox>(L"SpeedLimitBox"), 0))) * BYTES_PER_KILOBYTE;
    settings.retryAttempts = numberOf(element<Controls::NumberBox>(L"RetryAttemptsBox"), settings.retryAttempts);
    settings.retrySeconds = numberOf(element<Controls::NumberBox>(L"RetrySecondsBox"), settings.retrySeconds);
    settings.connectionsPerDownload = numberOf(element<Controls::NumberBox>(L"ConnectionsBox"), settings.connectionsPerDownload);
    settings.quotaEnabled = element<Controls::ToggleSwitch>(L"QuotaSwitch").IsOn();
    settings.quotaMegabytes = static_cast<uint64_t>(std::max(1, numberOf(element<Controls::NumberBox>(L"QuotaMbBox"), 1)));
    settings.quotaHours = numberOf(element<Controls::NumberBox>(L"QuotaHoursBox"), settings.quotaHours);
    settings.proxyMode = m_proxyMode.get();
    settings.proxyHost = textOf(element<Controls::TextBox>(L"ProxyHostBox"));
    settings.proxyPort = numberOf(element<Controls::NumberBox>(L"ProxyPortBox"), settings.proxyPort);
    settings.playSounds = element<Controls::ToggleSwitch>(L"SoundsSwitch").IsOn();
    settings.completedSound = textOf(element<Controls::TextBox>(L"CompletedSoundBox"));
    settings.failedSound = textOf(element<Controls::TextBox>(L"FailedSoundBox"));
    settings.theme = m_theme.get();
    settings.acrylicEnabled = element<Controls::ToggleSwitch>(L"AcrylicSwitch").IsOn();
    settings.backgroundOpacity = static_cast<int>(std::lround(element<Controls::Slider>(L"OpacitySlider").Value()));
    settings.glassWhenInactive = element<Controls::ToggleSwitch>(L"GlassInactiveSwitch").IsOn();
    return settings;
}

void SettingsWindow::showPage(const std::wstring& tag)
{
    for (const std::wstring_view page : PAGES) {
        element<Xaml::UIElement>(std::wstring(PAGE_PREFIX) + std::wstring(page)).Visibility(visibleWhen(page == tag));
    }
}

void SettingsWindow::loadCategoryForm(std::optional<size_t> index)
{
    element<Xaml::Controls::Control>(L"CategoryNameBox").IsEnabled(index.has_value());
    element<Xaml::Controls::Control>(L"CategoryTypesBox").IsEnabled(index.has_value());
    element<Xaml::Controls::Control>(L"CategoryFolderBox").IsEnabled(index.has_value());
    if (!index) {
        return;
    }
    const dl::Category& category = m_draft.categories[*index];
    m_loading = true;
    element<Controls::TextBox>(L"CategoryNameBox").Text(category.name);
    element<Controls::TextBox>(L"CategoryTypesBox").Text(dl::joinWords(category.extensions));
    element<Controls::TextBox>(L"CategoryFolderBox").Text(category.directory);
    m_loading = false;
}

void SettingsWindow::loadServerForm(std::optional<size_t> index)
{
    element<Xaml::Controls::Control>(L"ServerHostBox").IsEnabled(index.has_value());
    element<Xaml::Controls::Control>(L"ServerCountBox").IsEnabled(index.has_value());
    if (!index) {
        return;
    }
    m_loading = true;
    element<Controls::TextBox>(L"ServerHostBox").Text(m_draft.serverConnections[*index].host);
    element<Controls::NumberBox>(L"ServerCountBox").Value(m_draft.serverConnections[*index].connections);
    m_loading = false;
}

void SettingsWindow::loadLoginForm(std::optional<size_t> index)
{
    element<Xaml::Controls::Control>(L"LoginSiteBox").IsEnabled(index.has_value());
    element<Xaml::Controls::Control>(L"LoginUserBox").IsEnabled(index.has_value());
    element<Xaml::Controls::Control>(L"LoginPasswordBox").IsEnabled(index.has_value());
    if (!index) {
        return;
    }
    m_loading = true;
    element<Controls::TextBox>(L"LoginSiteBox").Text(m_draft.logins[*index].site);
    element<Controls::TextBox>(L"LoginUserBox").Text(m_draft.logins[*index].user);
    element<Controls::PasswordBox>(L"LoginPasswordBox").Password(m_draft.logins[*index].password);
    m_loading = false;
}

void SettingsWindow::previewAppearance()
{
    if (m_loading) {
        return;
    }
    const dl::Settings settings = read();
    element<Controls::TextBlock>(L"OpacityValue").Text(std::format(L"{}%", settings.backgroundOpacity));
    element<Xaml::Controls::Control>(L"OpacitySlider").IsEnabled(settings.acrylicEnabled);
    m_shell.applyAppearance(settings);
    m_callbacks.preview(settings);
}

void SettingsWindow::browseFolder(const Controls::TextBox& box)
{
    const std::optional<std::wstring> folder = pickFolder(windowHandle(m_shell.window()), textOf(box));
    if (folder) {
        box.Text(*folder);
    }
}

void SettingsWindow::browseSound(const Controls::TextBox& box)
{
    const std::optional<std::wstring> file = pickOpenFile(windowHandle(m_shell.window()), textOf(box), L"Sons (*.wav)", L"*.wav");
    if (file) {
        box.Text(*file);
    }
}

}  // namespace Downloader
