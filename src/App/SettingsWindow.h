#ifndef DOWNLOADER_APP_SETTINGS_WINDOW_H
#define DOWNLOADER_APP_SETTINGS_WINDOW_H

#include "FormControls.h"
#include "GlassBackdrop.h"
#include "Settings.h"

#include <functional>
#include <memory>

namespace Downloader {

// Janela de opções (abas numa navegação lateral). Edita uma cópia das
// configurações; "Salvar" entrega a cópia, "Cancelar" desfaz a prévia da aparência.
class SettingsWindow {
public:
    struct Callbacks {
        std::function<void(const dl::Settings&)> save;
        std::function<void(const dl::Settings&)> preview;  // aparência ao vivo
        std::function<void()> closed;
    };

    SettingsWindow(const dl::Settings& current, HICON icon, Callbacks callbacks);
    ~SettingsWindow();
    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    void show();
    void close();

private:
    void configureWindow(HICON icon);
    void bindNavigation();
    void bindChoices();
    void bindLists();
    void bindButtons();
    void bindAppearance();

    void load(const dl::Settings& settings);
    dl::Settings read() const;
    void showPage(const std::wstring& tag);
    void loadCategoryForm(std::optional<size_t> index);
    void loadServerForm(std::optional<size_t> index);
    void loadLoginForm(std::optional<size_t> index);
    void previewAppearance();
    void browseFolder(const winrt::Microsoft::UI::Xaml::Controls::TextBox& box);
    void browseSound(const winrt::Microsoft::UI::Xaml::Controls::TextBox& box);

    template <typename Element>
    Element element(std::wstring_view name) const;

    dl::Settings m_original;
    dl::Settings m_draft;
    Callbacks m_callbacks;
    bool m_loading = false;
    bool m_saved = false;

    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    std::unique_ptr<GlassBackdrop> m_glass;

    Choice<int> m_preventKeys;
    Choice<int> m_forceKeys;
    Choice<dl::DuplicatePolicy> m_duplicates;
    Choice<dl::ProxyMode> m_proxyMode;
    Choice<dl::AppTheme> m_theme;
    std::unique_ptr<ListEditor> m_categories;
    std::unique_ptr<ListEditor> m_servers;
    std::unique_ptr<ListEditor> m_logins;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_SETTINGS_WINDOW_H
