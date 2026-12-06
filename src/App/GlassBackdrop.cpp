#include "pch.h"

#include "GlassBackdrop.h"

#include <algorithm>
#include <array>
#include <utility>

namespace Downloader {

namespace {

namespace backdrops = winrt::Microsoft::UI::Composition::SystemBackdrops;
using winrt::Microsoft::UI::Xaml::ElementTheme;
using winrt::Windows::UI::Color;

// Colors and strengths taken from lumenhop: glass with almost no tint, the tone comes from the top layer.
constexpr Color DARK_BASE{.A = 255, .R = 12, .G = 18, .B = 24};
constexpr Color LIGHT_BASE{.A = 255, .R = 244, .G = 247, .B = 250};
constexpr Color DARK_FALLBACK{.A = 255, .R = 22, .G = 30, .B = 38};
constexpr float TINT_OPACITY = 0.0F;
constexpr float LUMINOSITY_OPACITY = 0.12F;
constexpr int OPAQUE_PERCENT = 100;
constexpr int MAX_ALPHA = 255;

constexpr std::array<std::pair<dl::AppTheme, ElementTheme>, 3> THEMES = {{
    {dl::AppTheme::System, ElementTheme::Default},
    {dl::AppTheme::Light, ElementTheme::Light},
    {dl::AppTheme::Dark, ElementTheme::Dark},
}};

ElementTheme elementThemeOf(dl::AppTheme theme)
{
    for (const auto& [appTheme, elementTheme] : THEMES) {
        if (appTheme == theme) {
            return elementTheme;
        }
    }

    return ElementTheme::Default;
}

Color withAlpha(Color color, int percent)
{
    color.A = static_cast<uint8_t>(std::clamp(percent, 0, OPAQUE_PERCENT) * MAX_ALPHA / OPAQUE_PERCENT);
    return color;
}

} // namespace

GlassBackdrop::GlassBackdrop(winrt::Microsoft::UI::Xaml::Window window,
                             winrt::Microsoft::UI::Xaml::FrameworkElement root)
    : m_window(std::move(window)), m_root(std::move(root))
{
    if (!backdrops::DesktopAcrylicController::IsSupported()) {
        return;
    }

    m_configuration = backdrops::SystemBackdropConfiguration();
    m_configuration.IsInputActive(true);
    m_controller = backdrops::DesktopAcrylicController();
    m_controller.TintOpacity(TINT_OPACITY);
    m_controller.LuminosityOpacity(LUMINOSITY_OPACITY);
    m_controller.AddSystemBackdropTarget(
        m_window.as<winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop>());
    m_controller.SetSystemBackdropConfiguration(m_configuration);

    // When not focused, Windows would swap the glass for a solid color; the "keep the glass" option stops it.
    m_activatedToken =
        m_window.Activated([this](auto&&, const winrt::Microsoft::UI::Xaml::WindowActivatedEventArgs& args) {
            const bool focused =
                args.WindowActivationState() != winrt::Microsoft::UI::Xaml::WindowActivationState::Deactivated;
            m_configuration.IsInputActive(focused || m_keepWhenInactive);
        });

    m_themeToken = m_root.ActualThemeChanged([this](auto&&, auto&&) { updateTheme(); });
    // The glass must be released while the window still exists (inside Closed); releasing it after
    // the window was destroyed crashes XAML.
    m_closedToken = m_window.Closed([this](auto&&, auto&&) { release(); });
    updateTheme();
}

GlassBackdrop::~GlassBackdrop()
{
    // A destructor must not throw; the system takes the glass back when the window goes.
    try {
        release();
    } catch (...) {
        return;
    }
}

void GlassBackdrop::release()
{
    if (!m_controller) {
        return;
    }

    m_window.Activated(m_activatedToken);
    m_window.Closed(m_closedToken);
    m_root.ActualThemeChanged(m_themeToken);
    m_controller.RemoveAllSystemBackdropTargets();
    m_controller.Close();
    m_controller = nullptr;
    m_configuration = nullptr;
}

void GlassBackdrop::apply(const dl::Settings& settings)
{
    m_acrylic = settings.acrylicEnabled;
    m_opacity = settings.backgroundOpacity;
    m_keepWhenInactive = settings.glassWhenInactive;
    m_root.RequestedTheme(elementThemeOf(settings.theme));
    updateTheme();
}

void GlassBackdrop::updateTheme()
{
    if (!m_controller) {
        updateColors();
        return;
    }

    {
        m_configuration.Theme(backdrops::SystemBackdropTheme::Light);

        if (isDark()) {
            m_configuration.Theme(backdrops::SystemBackdropTheme::Dark);
        }
    }

    updateColors();
}

void GlassBackdrop::updateColors()
{
    Color base = LIGHT_BASE;
    Color fallback = LIGHT_BASE;

    if (isDark()) {
        base = DARK_BASE;
        fallback = DARK_FALLBACK;
    }

    int opacity = OPAQUE_PERCENT;

    if (m_controller && m_acrylic) {
        m_controller.TintColor(base);
        m_controller.FallbackColor(fallback);
        opacity = m_opacity;
    }

    m_root.as<winrt::Microsoft::UI::Xaml::Controls::Panel>().Background(
        winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(withAlpha(base, opacity)));
}

bool GlassBackdrop::isDark() const
{
    return m_root.ActualTheme() == ElementTheme::Dark;
}

} // namespace Downloader
