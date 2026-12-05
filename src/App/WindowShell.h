#ifndef DOWNLOADER_APP_WINDOW_SHELL_H
#define DOWNLOADER_APP_WINDOW_SHELL_H

#include "GlassBackdrop.h"
#include "PerfTrace.h"
#include "Settings.h"

#include <functional>
#include <memory>
#include <string>

namespace Downloader {

struct WindowShellOptions {
    int xamlResource = 0;
    std::wstring title;
    std::wstring titleBarElement;  // x:Name of the drag area
    int width = 0;                 // in logical pixels (96 DPI)
    int height = 0;
    bool dialog = false;           // fixed size, no maximize/minimize, always on top
    bool fitHeight = false;        // height from the language labels (long data does not change the size)
};

// Reusable window shell: creates the window once (own title bar, presenter,
// icon, glass) and then only shows and hides it. Building the frame of a WinUI window costs ~100 ms
// (extending the title bar and changing the presenter are synchronous calls to DWM); by reusing it,
// that cost is paid only once, ideally before anyone asks for the window (prewarm).
class WindowShell {
public:
    WindowShell(const WindowShellOptions& options, HICON icon, const dl::Settings& settings);
    ~WindowShell();
    WindowShell(const WindowShell&) = delete;
    WindowShell& operator=(const WindowShell&) = delete;

    winrt::Microsoft::UI::Xaml::Window window() const;
    winrt::Microsoft::UI::Xaml::FrameworkElement root() const;

    template <typename Element>
    Element element(std::wstring_view name) const;

    // Draws the window once without showing it or stealing focus (gets the first layout ready).
    void prewarm();
    // Shows in front; the cloak only comes off after the new content was drawn.
    void present(const std::shared_ptr<PerfTrace>& trace = nullptr);
    // Hides (does not destroy). Closing with X also ends up here.
    void dismiss();
    void resize(int width, int height);
    // Fits the height to what the content asks for at the current width: never less than `minimumHeight` nor
    // more than 85% of the work area (past that, the data fields scroll).
    void fitToContent(int minimumHeight);
    void applyAppearance(const dl::Settings& settings);
    void onDismissed(std::function<void()> callback);
    bool isVisible() const;

    // Really closes (app exit).
    void destroy();

private:
    void configure(const WindowShellOptions& options, HICON icon);
    void applyCaptureScale();
    // Runs `done` after `frames` frames drawn with the content already loaded.
    void afterFrames(int frames, const std::shared_ptr<PerfTrace>& trace, const std::function<void()>& done);

    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    std::unique_ptr<GlassBackdrop> m_glass;
    std::function<void()> m_onDismissed;
    winrt::event_token m_renderingToken{};
    bool m_loaded = false;
    bool m_visible = false;
    bool m_destroying = false;
    bool m_fitHeight = false;
    int m_width = 0;
    int m_height = 0;
    int m_minimumHeight = 0;
};

template <typename Element>
Element WindowShell::element(std::wstring_view name) const
{
    return m_root.FindName(winrt::hstring(name)).as<Element>();
}

}  // namespace Downloader

#endif  // DOWNLOADER_APP_WINDOW_SHELL_H
