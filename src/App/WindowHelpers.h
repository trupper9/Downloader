#ifndef DOWNLOADER_APP_WINDOW_HELPERS_H
#define DOWNLOADER_APP_WINDOW_HELPERS_H

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace Downloader {

// Runs `action` only while the owner still lives (`alive` is the owner's flag, shared with queued work).
void runIfAlive(const std::weak_ptr<bool>& alive, const std::function<void()>& action);

// Queues `action` on the window thread, to run only while the owner still lives. The queued
// callback holds only shared pointers, so copying it can never throw inside WinRT.
void postIfAlive(const winrt::Microsoft::UI::Dispatching::DispatcherQueue& queue, const std::weak_ptr<bool>& alive,
                 std::function<void()> action);

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window);

// Size in "logical" pixels (96 DPI), converted to the monitor scale.
void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height);
void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window);
// Height of the work area of the window's monitor, in logical pixels (96 DPI).
int workAreaHeight(const winrt::Microsoft::UI::Xaml::Window& window);
void setWindowIcon(const winrt::Microsoft::UI::Xaml::Window& window, HICON icon);
void bringToFront(const winrt::Microsoft::UI::Xaml::Window& window);

HICON loadAppIcon();

// Extra scale to make the README images in high resolution (DOWNLOADER_UI_SCALE, between 1 and 3).
// Otherwise it is always 1: normal use never goes through here.
double captureScale();

// Icon (Segoe Fluent glyph) of the file type, from the extension.
std::wstring_view fileTypeGlyph(const std::wstring& fileName);

// Name, link and path of any length on one line, without changing the window size: if it does
// not fit, it is cut in the middle (start…end) and the end (the extension) stays visible. The full text
// goes in the tooltip. `enableMiddleTrim` turns on the recalculation when the width changes; call it
// once per TextBlock.
void enableMiddleTrim(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& block);
void setMiddleTrimmed(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& block, const std::wstring& text);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_WINDOW_HELPERS_H
