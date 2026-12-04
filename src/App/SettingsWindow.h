#ifndef DOWNLOADER_APP_SETTINGS_WINDOW_H
#define DOWNLOADER_APP_SETTINGS_WINDOW_H

#include "FormControls.h"
#include "Settings.h"
#include "WindowShell.h"

#include <functional>
#include <memory>

namespace Downloader {

// Janela de opções (abas numa navegação lateral). Edita uma cópia das
// configurações; "Salvar" entrega a cópia, "Cancelar" desfaz a prévia da aparência.
// Criada uma vez e reaproveitada: open() recarrega as configurações atuais.
class SettingsWindow {
public:
    struct Callbacks {
        std::function<void(const dl::Settings&)> save;
        std::function<void(const dl::Settings&)> preview;  // aparência ao vivo
        std::function<void()> checkUpdates;                  // "Procurar agora"
    };

    SettingsWindow(HICON icon, const dl::Settings& settings, Callbacks callbacks);
    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    void open(const dl::Settings& current, const std::shared_ptr<PerfTrace>& trace = nullptr);
    void prewarm();
    bool isOpen() const;
    // Versão instalada, resultado da última busca e se dá para buscar (só no app instalado).
    void setUpdateStatus(const std::wstring& version, const std::wstring& status, bool canCheck);

private:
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

    WindowShell m_shell;

    Choice<std::wstring> m_language;  // vazio = o idioma do Windows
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
