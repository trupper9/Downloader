#ifndef DOWNLOADER_APP_GLASS_BACKDROP_H
#define DOWNLOADER_APP_GLASS_BACKDROP_H

#include "Settings.h"

namespace Downloader {

// Glass background in the Windows Terminal style (the same as OctoWatch and lumenhop):
// very light system acrylic below and, on top, a solid layer with the opacity
// the user chose. The Windows compositor draws the glass: it costs the app nothing.
class GlassBackdrop {
public:
    GlassBackdrop(const winrt::Microsoft::UI::Xaml::Window& window, const winrt::Microsoft::UI::Xaml::FrameworkElement& root);
    ~GlassBackdrop();
    GlassBackdrop(const GlassBackdrop&) = delete;
    GlassBackdrop& operator=(const GlassBackdrop&) = delete;

    void apply(const dl::Settings& settings);

private:
    void release();
    void updateTheme();
    void updateColors();
    bool isDark() const;

    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root;
    winrt::Microsoft::UI::Composition::SystemBackdrops::DesktopAcrylicController m_controller{nullptr};
    winrt::Microsoft::UI::Composition::SystemBackdrops::SystemBackdropConfiguration m_configuration{nullptr};
    winrt::event_token m_activatedToken{};
    winrt::event_token m_themeToken{};
    winrt::event_token m_closedToken{};
    bool m_acrylic = true;
    int m_opacity = dl::DEFAULT_BACKGROUND_OPACITY;
    bool m_keepWhenInactive = true;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_GLASS_BACKDROP_H
