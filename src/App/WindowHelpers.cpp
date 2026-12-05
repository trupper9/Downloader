#include "pch.h"

#include "WindowHelpers.h"

#include "resource.h"

#include <algorithm>
#include <cstdlib>


namespace Downloader {

namespace {

constexpr UINT BASE_DPI = 96;
constexpr double MAX_CAPTURE_SCALE = 3.0;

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

double captureScale()
{
    static const double value = [] {
        wchar_t text[16] = {};
        const DWORD length = GetEnvironmentVariableW(L"DOWNLOADER_UI_SCALE", text, 16);

        if (length == 0 || length >= 16) {
            return 1.0;
        }

        return std::clamp(_wtof(text), 1.0, MAX_CAPTURE_SCALE);
    }();

    return value;
}

HICON loadAppIcon()
{
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 0, 0,
                                         LR_DEFAULTSIZE | LR_SHARED));
}

}  // namespace Downloader
