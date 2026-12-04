#ifndef DOWNLOADER_APP_TRAY_ICON_H
#define DOWNLOADER_APP_TRAY_ICON_H

#include <functional>
#include <string>
#include <vector>

namespace Downloader {

// Ícone na área de notificação (bandeja) com menu de contexto e balões de aviso.
// Precisa ser criado na thread da janela: é o loop de mensagens dela que entrega os cliques.
class TrayIcon {
public:
    struct MenuItem {
        std::wstring text;
        std::function<void()> action;  // vazio = separador
    };

    // `balloonIcon` aparece nos avisos; o ícone da bandeja em si é trocado com setIcon().
    TrayIcon(HICON balloonIcon, const std::wstring& tooltip, std::function<void()> onOpen, std::vector<MenuItem> menu);
    ~TrayIcon();
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    void setIcon(HICON icon);
    void setTooltip(const std::wstring& tooltip);
    void notify(const std::wstring& title, const std::wstring& text);
    void onThemeChanged(std::function<void()> callback);  // tema claro/escuro ou DPI mudou
    void watchClipboard(std::function<void()> callback);  // vazio = parar de observar

private:
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);
    void addIcon();
    void showMenu();

    HWND m_window = nullptr;
    HICON m_icon = nullptr;
    HICON m_balloonIcon = nullptr;
    std::wstring m_tooltip;
    std::function<void()> m_onOpen;
    std::function<void()> m_onThemeChanged;
    std::function<void()> m_onClipboard;
    std::vector<MenuItem> m_menu;
    UINT m_taskbarCreated = 0;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_TRAY_ICON_H
