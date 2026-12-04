#ifndef DOWNLOADER_APP_WINDOW_HELPERS_H
#define DOWNLOADER_APP_WINDOW_HELPERS_H

namespace Downloader {

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window);

// Tamanho em pixels "lógicos" (96 DPI), convertido para a escala do monitor.
void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height);
void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window);
void setWindowIcon(const winrt::Microsoft::UI::Xaml::Window& window, HICON icon);
void bringToFront(const winrt::Microsoft::UI::Xaml::Window& window);

// Sem piscar: a janela fica oculta para o compositor (cloak) até o conteúdo carregar e desenhar,
// e volta a ser oculta antes de fechar. Sem isso aparece um quadro preto ao abrir e um branco
// ao fechar. Chame logo depois de criar a janela, antes de ativá-la.
void openWithoutFlash(const winrt::Microsoft::UI::Xaml::Window& window, const winrt::Microsoft::UI::Xaml::FrameworkElement& root);
void closeWithoutFlash(const winrt::Microsoft::UI::Xaml::Window& window);

HICON loadAppIcon();

}  // namespace Downloader

#endif  // DOWNLOADER_APP_WINDOW_HELPERS_H
