#ifndef DOWNLOADER_APP_WINDOW_HELPERS_H
#define DOWNLOADER_APP_WINDOW_HELPERS_H

namespace Downloader {

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window);

// Tamanho em pixels "lógicos" (96 DPI), convertido para a escala do monitor.
void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height);
void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window);
void setWindowIcon(const winrt::Microsoft::UI::Xaml::Window& window, HICON icon);
void bringToFront(const winrt::Microsoft::UI::Xaml::Window& window);

HICON loadAppIcon();

// Escala extra para gerar as imagens do README em alta resolução (DOWNLOADER_UI_SCALE, entre 1 e 3).
// Fora disso é sempre 1: o uso normal nunca passa por aqui.
double captureScale();

}  // namespace Downloader

#endif  // DOWNLOADER_APP_WINDOW_HELPERS_H
