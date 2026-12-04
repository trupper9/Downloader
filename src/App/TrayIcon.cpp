#include "pch.h"

#include "TrayIcon.h"

#include <algorithm>
#include <iterator>

#pragma comment(lib, "shell32.lib")

namespace Downloader {

namespace {

constexpr wchar_t WINDOW_CLASS[] = L"DownloaderTrayWindow";
constexpr UINT TRAY_CALLBACK = WM_APP + 1;
constexpr UINT ICON_ID = 1;
constexpr UINT FIRST_MENU_COMMAND = 100;

void copyText(wchar_t* target, size_t capacity, const std::wstring& text)
{
    const size_t count = std::min(text.size(), capacity - 1);
    std::copy_n(text.begin(), count, target);
    target[count] = L'\0';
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
    static const bool registered = [] {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = WINDOW_CLASS;

        return RegisterClassExW(&windowClass) != 0;
    }();
    (void)registered;
}

}  // namespace

TrayIcon::TrayIcon(HICON balloonIcon, const std::wstring& tooltip, std::function<void()> onOpen,
                   std::vector<MenuItem> menu)
    : m_icon(balloonIcon), m_balloonIcon(balloonIcon), m_tooltip(tooltip), m_onOpen(std::move(onOpen)),
      m_menu(std::move(menu))
{
    registerWindowClass();
    // Janela oculta que recebe os cliques do ícone. Não pode ser HWND_MESSAGE: essas não recebem
    // o aviso de troca de tema (WM_SETTINGCHANGE), que é enviado só a janelas de nível superior.
    m_window = CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    SetWindowLongPtrW(m_window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    SetWindowLongPtrW(m_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&TrayIcon::windowProc));
    m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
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
    copyText(data.szTip, std::size(data.szTip), m_tooltip);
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
    copyText(data.szInfoTitle, std::size(data.szInfoTitle), title);
    copyText(data.szInfo, std::size(data.szInfo), text);
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

LRESULT CALLBACK TrayIcon::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    if (self == nullptr) {
        return DefWindowProcW(window, message, wParam, lParam);
    }

    return self->handle(message, wParam, lParam);
}

LRESULT TrayIcon::handle(UINT message, WPARAM wParam, LPARAM lParam)
{
    // O Explorer reiniciou: o ícone sumiu e precisa ser recolocado.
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
    copyText(data.szTip, std::size(data.szTip), m_tooltip);
    Shell_NotifyIconW(NIM_ADD, &data);
}

void TrayIcon::showMenu()
{
    const HMENU menu = CreatePopupMenu();

    for (size_t i = 0; i < m_menu.size(); ++i) {
        if (!m_menu[i].action) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            continue;
        }

        AppendMenuW(menu, MF_STRING, FIRST_MENU_COMMAND + i, m_menu[i].text.c_str());
    }

    POINT cursor{};
    GetCursorPos(&cursor);
    // Sem isso o menu não fecha ao clicar fora dele (comportamento documentado do Windows).
    SetForegroundWindow(m_window);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, cursor.x, cursor.y, 0,
                                        m_window, nullptr);
    DestroyMenu(menu);

    if (command < FIRST_MENU_COMMAND || command >= FIRST_MENU_COMMAND + m_menu.size()) {
        return;
    }

    m_menu[command - FIRST_MENU_COMMAND].action();
}

}  // namespace Downloader
