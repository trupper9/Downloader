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
    std::wstring titleBarElement;  // x:Name da área arrastável
    int width = 0;                 // em pixels lógicos (96 DPI)
    int height = 0;
    bool dialog = false;           // tamanho fixo, sem maximizar/minimizar, sempre por cima
    bool fitHeight = false;        // altura pelos rótulos do idioma (dados longos não mudam o tamanho)
};

// Casca reaproveitável de janela: cria a janela uma vez (barra de título própria, presenter,
// ícone, vidro) e depois só mostra e esconde. Montar a moldura de uma janela WinUI custa ~100 ms
// (estender a barra de título e mudar o presenter são chamadas síncronas ao DWM); reaproveitando,
// esse custo é pago uma vez só, de preferência antes de alguém pedir a janela (prewarm).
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

    // Desenha a janela uma vez sem mostrar nem roubar o foco (deixa o primeiro layout pronto).
    void prewarm();
    // Mostra na frente; o cloak só sai depois que o conteúdo novo foi desenhado.
    void present(const std::shared_ptr<PerfTrace>& trace = nullptr);
    // Esconde (não destrói). Fechar pelo X também chega aqui.
    void dismiss();
    void resize(int width, int height);
    // Ajusta a altura ao que o conteúdo pede na largura atual: nunca menos que `minimumHeight` nem
    // mais que 85% da área de trabalho (passando disso, quem rola são os campos de dados).
    void fitToContent(int minimumHeight);
    void applyAppearance(const dl::Settings& settings);
    void onDismissed(std::function<void()> callback);
    bool isVisible() const;

    // Fecha de verdade (saída do app).
    void destroy();

private:
    void configure(const WindowShellOptions& options, HICON icon);
    void applyCaptureScale();
    // Roda `done` depois de `frames` quadros desenhados com o conteúdo já carregado.
    void afterFrames(int frames, const std::shared_ptr<PerfTrace>& trace, std::function<void()> done);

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
