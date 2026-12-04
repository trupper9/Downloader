#include "pch.h"

#include "WindowHelpers.h"

#include "resource.h"

#include <dwmapi.h>

#include <memory>

#pragma comment(lib, "dwmapi.lib")

namespace Downloader {

namespace {

constexpr UINT BASE_DPI = 96;
// Quadros a esperar depois do Loaded: o primeiro desenha o XAML, o seguinte já tem o vidro.
constexpr int FRAMES_BEFORE_REVEAL = 2;

void setCloaked(HWND window, bool cloaked)
{
    const BOOL value = cloaked;
    DwmSetWindowAttribute(window, DWMWA_CLOAK, &value, sizeof(value));
}

void revealAfterFrames(const winrt::Microsoft::UI::Xaml::Window& window)
{
    using winrt::Microsoft::UI::Xaml::Media::CompositionTarget;
    auto token = std::make_shared<winrt::event_token>();
    auto frames = std::make_shared<int>(0);
    *token = CompositionTarget::Rendering([window, token, frames](auto&&, auto&&) {
        ++*frames;
        if (*frames < FRAMES_BEFORE_REVEAL) {
            return;
        }
        CompositionTarget::Rendering(*token);
        setCloaked(windowHandle(window), false);
    });
}

int scale(int logical, UINT dpi)
{
    return MulDiv(logical, static_cast<int>(dpi), static_cast<int>(BASE_DPI));
}

}  // namespace

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window)
{
    return winrt::Microsoft::UI::GetWindowFromWindowId(window.AppWindow().Id());
}

void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height)
{
    const UINT dpi = GetDpiForWindow(windowHandle(window));
    window.AppWindow().Resize({scale(width, dpi), scale(height, dpi)});
}

void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window)
{
    using winrt::Microsoft::UI::Windowing::DisplayArea;
    using winrt::Microsoft::UI::Windowing::DisplayAreaFallback;
    const auto appWindow = window.AppWindow();
    const auto area = DisplayArea::GetFromWindowId(appWindow.Id(), DisplayAreaFallback::Nearest).WorkArea();
    const auto size = appWindow.Size();
    appWindow.Move({area.X + (area.Width - size.Width) / 2, area.Y + (area.Height - size.Height) / 2});
}

void setWindowIcon(const winrt::Microsoft::UI::Xaml::Window& window, HICON icon)
{
    window.AppWindow().SetIcon(winrt::Microsoft::UI::GetIconIdFromIcon(icon));
}

void bringToFront(const winrt::Microsoft::UI::Xaml::Window& window)
{
    const HWND handle = windowHandle(window);
    window.AppWindow().Show();
    if (IsIconic(handle)) {
        ShowWindow(handle, SW_RESTORE);
    }
    window.Activate();
    SetForegroundWindow(handle);
}

void openWithoutFlash(const winrt::Microsoft::UI::Xaml::Window& window, const winrt::Microsoft::UI::Xaml::FrameworkElement& root)
{
    setCloaked(windowHandle(window), true);
    auto loadedToken = std::make_shared<winrt::event_token>();
    *loadedToken = root.Loaded([window, root, loadedToken](auto&&, auto&&) {
        root.Loaded(*loadedToken);
        revealAfterFrames(window);
    });
    // Fechar pelo X: some antes de o Windows apagar o fundo da janela.
    window.AppWindow().Closing([window](auto&&, const winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs& args) {
        if (!args.Cancel()) {
            setCloaked(windowHandle(window), true);
        }
    });
}

void closeWithoutFlash(const winrt::Microsoft::UI::Xaml::Window& window)
{
    setCloaked(windowHandle(window), true);
    window.Close();
}

HICON loadAppIcon()
{
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 0, 0,
                                         LR_DEFAULTSIZE | LR_SHARED));
}

}  // namespace Downloader
