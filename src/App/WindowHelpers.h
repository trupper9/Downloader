#ifndef DOWNLOADER_APP_WINDOW_HELPERS_H
#define DOWNLOADER_APP_WINDOW_HELPERS_H

#include <string>
#include <string_view>

namespace Downloader {

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window);

// Tamanho em pixels "lógicos" (96 DPI), convertido para a escala do monitor.
void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height);
void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window);
// Altura da área de trabalho do monitor da janela, em pixels lógicos (96 DPI).
int workAreaHeight(const winrt::Microsoft::UI::Xaml::Window& window);
void setWindowIcon(const winrt::Microsoft::UI::Xaml::Window& window, HICON icon);
void bringToFront(const winrt::Microsoft::UI::Xaml::Window& window);

HICON loadAppIcon();

// Escala extra para gerar as imagens do README em alta resolução (DOWNLOADER_UI_SCALE, entre 1 e 3).
// Fora disso é sempre 1: o uso normal nunca passa por aqui.
double captureScale();

// Ícone (glifo Segoe Fluent) do tipo do arquivo, pela extensão.
std::wstring_view fileTypeGlyph(const std::wstring& fileName);

// Nome, link e caminho de qualquer tamanho numa linha só, sem mudar o tamanho da janela: se não
// couber, corta no meio (começo…fim) e o fim (a extensão) continua visível. O texto inteiro fica na
// dica. `enableMiddleTrim` liga o recálculo quando a largura muda; chame uma vez por TextBlock.
void enableMiddleTrim(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& block);
void setMiddleTrimmed(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& block, const std::wstring& text);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_WINDOW_HELPERS_H
