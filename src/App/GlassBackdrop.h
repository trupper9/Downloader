#ifndef DOWNLOADER_APP_GLASS_BACKDROP_H
#define DOWNLOADER_APP_GLASS_BACKDROP_H

#include "Settings.h"

namespace Downloader {

// Fundo de vidro no estilo do Windows Terminal (o mesmo do OctoWatch e do lumenhop):
// acrílico do sistema bem claro por baixo e, por cima, uma camada sólida com a opacidade
// escolhida pelo usuário. O compositor do Windows desenha o vidro: não custa nada ao app.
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
