#include "pch.h"

#include "WindowShell.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <dwmapi.h>

#include "WindowHelpers.h"
#include "XamlLoader.h"

#pragma comment(lib, "dwmapi.lib")

namespace Downloader {

namespace {

// The Rendering event comes BEFORE the frame is presented: removing the cloak on the first one would
// show the old surface of the window (black while it was hidden). So it always
// waits one frame more than seems needed. On the first showing the glass still needs
// one more frame to come in.
constexpr int FIRST_SHOW_FRAMES = 3;
constexpr int NEXT_SHOW_FRAMES = 2;
constexpr double MAX_SCREEN_SHARE = 0.85;
// Slack for rounding the measure.
constexpr int FRAME_ALLOWANCE = 2;

void setCloaked(HWND window, bool cloaked)
{
    const BOOL value = static_cast<const BOOL>(cloaked);
    DwmSetWindowAttribute(window, DWMWA_CLOAK, &value, sizeof(value));
}

} // namespace

WindowShell::WindowShell(const WindowShellOptions& options, HICON icon, const dl::Settings& settings)
{
    m_root = loadXaml(options.xamlResource);
    m_window.Content(m_root);
    applyCaptureScale();
    setCloaked(windowHandle(m_window), true);
    configure(options, icon);
    m_glass = std::make_unique<GlassBackdrop>(m_window, m_root);
    m_glass->apply(settings);
    m_root.Loaded([this](auto&&, auto&&) { m_loaded = true; });
    // The X hides the window so it can be reused; only the app exit really closes it.
    m_window.AppWindow().Closing(
        [this](auto&&, const winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs& args) {
            if (m_destroying) {
                return;
            }

            args.Cancel(true);
            dismiss();
        });
}

WindowShell::~WindowShell()
{
    // A destructor must not throw; a window that cannot close cleanly goes with the process.
    try {
        destroy();
    } catch (...) {
        return;
    }
}

winrt::Microsoft::UI::Xaml::Window WindowShell::window() const
{
    return m_window;
}

winrt::Microsoft::UI::Xaml::FrameworkElement WindowShell::root() const
{
    return m_root;
}

// Only for the README images: the content goes inside a Viewbox, which draws everything enlarged (sharp
// text, not a stretched image) and follows the window size.
void WindowShell::applyCaptureScale()
{
    const double factor = captureScale();

    if (factor <= 1.0) {
        return;
    }

    const winrt::Microsoft::UI::Xaml::Controls::Viewbox box;
    m_window.Content(nullptr);
    box.Child(m_root);
    m_window.Content(box);
    m_window.SizeChanged([this, factor](auto&&, const winrt::Microsoft::UI::Xaml::WindowSizeChangedEventArgs& args) {
        m_root.Width(args.Size().Width / factor);
        m_root.Height(args.Size().Height / factor);
    });
}

void WindowShell::configure(const WindowShellOptions& options, HICON icon)
{
    using winrt::Microsoft::UI::Windowing::OverlappedPresenter;
    m_window.Title(options.title);
    m_window.ExtendsContentIntoTitleBar(true);
    m_window.SetTitleBar(element<winrt::Microsoft::UI::Xaml::UIElement>(options.titleBarElement));

    if (options.dialog) {
        const OverlappedPresenter presenter = m_window.AppWindow().Presenter().as<OverlappedPresenter>();
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
        presenter.IsAlwaysOnTop(true);
    }

    // In the enlarged images, the minimize/close buttons (drawn by Windows) grow too.
    if (captureScale() > 1.0) {
        m_window.AppWindow().TitleBar().PreferredHeightOption(
            winrt::Microsoft::UI::Windowing::TitleBarHeightOption::Tall);
    }

    setWindowIcon(m_window, icon);
    m_fitHeight = options.fitHeight;
    m_minimumHeight = options.height;
    resize(options.width, options.height);
}

void WindowShell::prewarm()
{
    if (m_visible || m_loaded) {
        return;
    }

    // Shows covered (cloak) and without activating: XAML does the first layout and drawing now, away from
    // the click; after the first frame it goes back to hidden.
    m_window.AppWindow().Show(false);
    afterFrames(NEXT_SHOW_FRAMES, nullptr, [this] {
        if (!m_visible) {
            m_window.AppWindow().Hide();
        }
    });
}

void WindowShell::present(const std::shared_ptr<PerfTrace>& trace)
{
    HWND handle = windowHandle(m_window);
    int frames = NEXT_SHOW_FRAMES;

    if (!m_loaded) {
        frames = FIRST_SHOW_FRAMES;
    }

    if (!m_visible) {
        setCloaked(handle, true);

        if (m_fitHeight) {
            fitToContent(m_minimumHeight);
        }

        centerOnScreen(m_window);
    }

    m_visible = true;
    bringToFront(m_window);
    perfMark(trace, L"activated");
    afterFrames(frames, trace, [this, trace] {
        if (m_visible) {
            HWND shown = windowHandle(m_window);
            setCloaked(shown, false);
            // While covered, Windows skips this window: if the one that opened it hides in the meantime (the
            // new download window after "Download"), the focus goes to the browser behind. Now that it shows,
            // it takes the focus back (allowed: the last click was in this app).
            SetForegroundWindow(shown);
        }

        perfMark(trace, L"VISIBLE");
    });
}

void WindowShell::dismiss()
{
    if (!m_visible) {
        return;
    }

    m_visible = false;
    // Disappears first (cloak) and only then hides: this way Windows does not paint the empty background.
    setCloaked(windowHandle(m_window), true);
    m_window.AppWindow().Hide();

    if (m_onDismissed) {
        m_onDismissed();
    }
}

void WindowShell::resize(int width, int height)
{
    m_width = width;
    m_height = height;
    const double factor = captureScale();
    resizeForDpi(m_window, static_cast<int>(width * factor), static_cast<int>(height * factor));
}

void WindowShell::fitToContent(int minimumHeight)
{
    m_minimumHeight = minimumHeight;

    // In the enlarged images the content height is fixed by the window; measure without it and put it back.
    const double fixedHeight = m_root.Height();
    m_root.Height(std::numeric_limits<double>::quiet_NaN());
    m_root.Measure({static_cast<float>(m_width), std::numeric_limits<float>::infinity()});
    m_root.Height(fixedHeight);
    int height = static_cast<int>(std::ceil(m_root.DesiredSize().Height)) + FRAME_ALLOWANCE;

    height = std::max(minimumHeight, height);

    const int limit = static_cast<int>(workAreaHeight(m_window) * MAX_SCREEN_SHARE);

    // In the enlarged README images the window may go past the screen (it is captured whole).
    if (height > limit && captureScale() <= 1.0) {
        height = limit;
    }

    if (height == m_height) {
        return;
    }

    resize(m_width, height);
}

void WindowShell::applyAppearance(const dl::Settings& settings)
{
    m_glass->apply(settings);
}

void WindowShell::onDismissed(std::function<void()> callback)
{
    m_onDismissed = std::move(callback);
}

bool WindowShell::isVisible() const
{
    return m_visible;
}

void WindowShell::destroy()
{
    if (m_destroying) {
        return;
    }

    m_destroying = true;
    winrt::Microsoft::UI::Xaml::Media::CompositionTarget::Rendering(m_renderingToken);
    setCloaked(windowHandle(m_window), true);
    m_window.Close();
}

void WindowShell::afterFrames(int frames, const std::shared_ptr<PerfTrace>& trace, const std::function<void()>& done)
{
    using winrt::Microsoft::UI::Xaml::Media::CompositionTarget;
    CompositionTarget::Rendering(m_renderingToken);
    auto remaining = std::make_shared<int>(frames);
    m_renderingToken = CompositionTarget::Rendering([this, remaining, trace, done](auto&&, auto&&) {
        // Before the first layout the frame is still empty: it does not count.
        if (!m_loaded) {
            return;
        }

        --*remaining;
        perfMark(trace, L"frame drawn");

        if (*remaining > 0) {
            return;
        }

        CompositionTarget::Rendering(m_renderingToken);
        m_renderingToken = {};
        done();
    });
}

} // namespace Downloader
