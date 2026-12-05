#include "pch.h"

#include "TrayIcon.h"

#include <algorithm>
#include <bit>
#include <iterator>
#include <span>
#include <utility>

#pragma comment(lib, "shell32.lib")

namespace Downloader {

namespace {

constexpr const wchar_t* WINDOW_CLASS = L"DownloaderTrayWindow";
constexpr UINT TRAY_CALLBACK = WM_APP + 1;
constexpr UINT ICON_ID = 1;
constexpr UINT FIRST_MENU_COMMAND = 100;

// Copies as much of the text as fits into a fixed field of NOTIFYICONDATA, always ending with zero.
void copyText(std::span<wchar_t> target, const std::wstring& text)
{
    const size_t count = std::min(text.size(), target.size() - 1);
    std::copy_n(text.begin(), count, target.begin());
    target.subspan(count).front() = L'\0';
}

NOTIFYICONDATAW baseData(HWND window)
{
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = ICON_ID;

    return data;
}

void registerWindowClass()
{
    [[maybe_unused]] static const bool registered = [] {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = WINDOW_CLASS;

        return RegisterClassExW(&windowClass) != 0;
    }();
}

// Hidden window that receives the icon clicks. It cannot be HWND_MESSAGE: those do not receive
// the theme change notice (WM_SETTINGCHANGE), which is only sent to top-level windows.
HWND createTrayWindow()
{
    registerWindowClass();

    return CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
}

}  // namespace

TrayIcon::TrayIcon(HICON balloonIcon, std::wstring tooltip, std::function<void()> onOpen,
                   std::vector<MenuItem> menu)
    : m_window(createTrayWindow()), m_icon(balloonIcon), m_balloonIcon(balloonIcon), m_tooltip(std::move(tooltip)),
      m_onOpen(std::move(onOpen)), m_menu(std::move(menu)), m_taskbarCreated(RegisterWindowMessageW(L"TaskbarCreated"))
{
    SetWindowLongPtrW(m_window, GWLP_USERDATA, std::bit_cast<LONG_PTR>(this));
    SetWindowLongPtrW(m_window, GWLP_WNDPROC, std::bit_cast<LONG_PTR>(&TrayIcon::windowProc));
    addIcon();
}

TrayIcon::~TrayIcon()
{
    watchClipboard(nullptr);
    NOTIFYICONDATAW data = baseData(m_window);
    Shell_NotifyIconW(NIM_DELETE, &data);
    DestroyWindow(m_window);
}

void TrayIcon::setIcon(HICON icon)
{
    m_icon = icon;
    NOTIFYICONDATAW data = baseData(m_window);
    data.uFlags = NIF_ICON;
    data.hIcon = icon;
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::setTooltip(const std::wstring& tooltip)
{
    if (tooltip == m_tooltip) {
        return;
    }

    m_tooltip = tooltip;
    NOTIFYICONDATAW data = baseData(m_window);
    data.uFlags = NIF_TIP;
    copyText(data.szTip, m_tooltip);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void TrayIcon::onThemeChanged(std::function<void()> callback)
{
    m_onThemeChanged = std::move(callback);
}

void TrayIcon::watchClipboard(std::function<void()> callback)
{
    const bool wasWatching = static_cast<bool>(m_onClipboard);
    m_onClipboard = std::move(callback);
    const bool watching = static_cast<bool>(m_onClipboard);

    if (watching && !wasWatching) {
        AddClipboardFormatListener(m_window);
    }

    if (!watching && wasWatching) {
        RemoveClipboardFormatListener(m_window);
    }
}

void TrayIcon::notify(const std::wstring& title, const std::wstring& text)
{
    NOTIFYICONDATAW data = baseData(m_window);
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
    data.hBalloonIcon = m_balloonIcon;
    copyText(data.szInfoTitle, title);
    copyText(data.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

LRESULT CALLBACK TrayIcon::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* self = std::bit_cast<TrayIcon*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    if (self == nullptr) {
        return DefWindowProcW(window, message, wParam, lParam);
    }

    return self->handle(message, wParam, lParam);
}

LRESULT TrayIcon::handle(UINT message, WPARAM wParam, LPARAM lParam)
{
    // Explorer restarted: the icon is gone and must be added again.
    if (message == m_taskbarCreated) {
        addIcon();
        return 0;
    }

    if ((message == WM_SETTINGCHANGE || message == WM_DPICHANGED || message == WM_DISPLAYCHANGE) && m_onThemeChanged) {
        m_onThemeChanged();
        return DefWindowProcW(m_window, message, wParam, lParam);
    }

    if (message == WM_CLIPBOARDUPDATE && m_onClipboard) {
        m_onClipboard();
        return 0;
    }

    if (message != TRAY_CALLBACK) {
        return DefWindowProcW(m_window, message, wParam, lParam);
    }

    const UINT mouse = LOWORD(lParam);

    if (mouse == WM_LBUTTONDBLCLK || mouse == NIN_BALLOONUSERCLICK) {
        m_onOpen();
        return 0;
    }

    if (mouse == WM_RBUTTONUP || mouse == WM_CONTEXTMENU) {
        showMenu();
    }

    return 0;
}

void TrayIcon::addIcon()
{
    NOTIFYICONDATAW data = baseData(m_window);
    data.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    data.uCallbackMessage = TRAY_CALLBACK;
    data.hIcon = m_icon;
    copyText(data.szTip, m_tooltip);
    Shell_NotifyIconW(NIM_ADD, &data);
}

void TrayIcon::showMenu()
{
    HMENU menu = CreatePopupMenu();

    for (size_t i = 0; i < m_menu.size(); ++i) {
        const MenuItem& item = m_menu.at(i);

        if (!item.action) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            continue;
        }

        AppendMenuW(menu, MF_STRING, FIRST_MENU_COMMAND + i, item.text.c_str());
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    // Without this the menu does not close when clicking outside it (documented Windows behavior).
    SetForegroundWindow(m_window);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, cursor.x, cursor.y, 0,
                                        m_window, nullptr);
    DestroyMenu(menu);

    if (command < FIRST_MENU_COMMAND || command >= FIRST_MENU_COMMAND + m_menu.size()) {
        return;
    }

    m_menu.at(command - FIRST_MENU_COMMAND).action();
}

}  // namespace Downloader
