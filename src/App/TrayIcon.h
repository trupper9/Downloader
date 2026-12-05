#ifndef DOWNLOADER_APP_TRAY_ICON_H
#define DOWNLOADER_APP_TRAY_ICON_H

#include <functional>
#include <string>
#include <vector>

namespace Downloader {

// Icon in the notification area (tray) with a context menu and balloon notices.
// Must be created on the window thread: its message loop delivers the clicks.
class TrayIcon {
public:
    struct MenuItem {
        std::wstring text;
        std::function<void()> action;  // empty = separator
    };

    // `balloonIcon` shows in the notices; the tray icon itself is changed with setIcon().
    TrayIcon(HICON balloonIcon, const std::wstring& tooltip, std::function<void()> onOpen, std::vector<MenuItem> menu);
    ~TrayIcon();
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    void setIcon(HICON icon);
    void setTooltip(const std::wstring& tooltip);
    void notify(const std::wstring& title, const std::wstring& text);
    void onThemeChanged(std::function<void()> callback);  // light/dark theme or DPI changed
    void watchClipboard(std::function<void()> callback);  // empty = stop watching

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
