#include "pch.h"

#include "WindowShell.h"

#include "WindowHelpers.h"
#include "XamlLoader.h"

#include <dwmapi.h>

#include <cmath>
#include <limits>

#pragma comment(lib, "dwmapi.lib")

namespace Downloader {

namespace {

// O evento Rendering vem ANTES de o quadro ser apresentado: tirar o cloak no primeiro deixaria
// aparecer a superfície antiga da janela (preta enquanto ela esteve escondida). Por isso sempre
// espera um quadro a mais do que parece necessário. Na primeira exibição o vidro ainda precisa de
// mais um quadro para entrar.
constexpr int FIRST_SHOW_FRAMES = 3;
constexpr int NEXT_SHOW_FRAMES = 2;
constexpr double MAX_SCREEN_SHARE = 0.85;
// Folga para arredondamento da medida.
constexpr int FRAME_ALLOWANCE = 2;

void setCloaked(HWND window, bool cloaked)
{
    const BOOL value = cloaked;
    DwmSetWindowAttribute(window, DWMWA_CLOAK, &value, sizeof(value));
}

}  // namespace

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
    // O X esconde a janela para ela ser reaproveitada; só a saída do app fecha de verdade.
    m_window.AppWindow().Closing([this](auto&&, const winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs& args) {
        if (m_destroying) {
            return;
        }

        args.Cancel(true);
        dismiss();
    });
}

WindowShell::~WindowShell()
{
    destroy();
}

winrt::Microsoft::UI::Xaml::Window WindowShell::window() const
{
    return m_window;
}

winrt::Microsoft::UI::Xaml::FrameworkElement WindowShell::root() const
{
    return m_root;
}

// Só para as imagens do README: o conteúdo vai dentro de um Viewbox, que desenha tudo ampliado (texto
// nítido, não é uma imagem esticada) e acompanha o tamanho da janela.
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

    // Nas imagens ampliadas, os botões de minimizar/fechar (desenhados pelo Windows) crescem junto.
    if (captureScale() > 1.0) {
        m_window.AppWindow().TitleBar().PreferredHeightOption(winrt::Microsoft::UI::Windowing::TitleBarHeightOption::Tall);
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

    // Mostra coberta (cloak) e sem ativar: o XAML faz o primeiro layout e desenho agora, longe do
    // clique; depois do primeiro quadro ela volta a ficar escondida.
    m_window.AppWindow().Show(false);
    afterFrames(NEXT_SHOW_FRAMES, nullptr, [this] {
        if (!m_visible) {
            m_window.AppWindow().Hide();
        }
    });
}

void WindowShell::present(const std::shared_ptr<PerfTrace>& trace)
{
    const HWND handle = windowHandle(m_window);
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
    perfMark(trace, L"ativada");
    afterFrames(frames, trace, [this, trace] {
        if (m_visible) {
            setCloaked(windowHandle(m_window), false);
        }

        perfMark(trace, L"VISÍVEL");
    });
}

void WindowShell::dismiss()
{
    if (!m_visible) {
        return;
    }

    m_visible = false;
    // Some primeiro (cloak) e só então esconde: assim o Windows não pinta o fundo vazio.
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

    // Nas imagens ampliadas a altura do conteúdo é fixada pela janela; mede sem ela e devolve depois.
    const double fixedHeight = m_root.Height();
    m_root.Height(std::numeric_limits<double>::quiet_NaN());
    m_root.Measure({static_cast<float>(m_width), std::numeric_limits<float>::infinity()});
    m_root.Height(fixedHeight);
    int height = static_cast<int>(std::ceil(m_root.DesiredSize().Height)) + FRAME_ALLOWANCE;

    if (height < minimumHeight) {
        height = minimumHeight;
    }

    const int limit = static_cast<int>(workAreaHeight(m_window) * MAX_SCREEN_SHARE);

    // Nas imagens ampliadas do README a janela pode passar da tela (ela é capturada inteira).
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

void WindowShell::afterFrames(int frames, const std::shared_ptr<PerfTrace>& trace, std::function<void()> done)
{
    using winrt::Microsoft::UI::Xaml::Media::CompositionTarget;
    CompositionTarget::Rendering(m_renderingToken);
    auto remaining = std::make_shared<int>(frames);
    m_renderingToken = CompositionTarget::Rendering([this, remaining, trace, done](auto&&, auto&&) {
        // Antes do primeiro layout o quadro ainda está vazio: não conta.
        if (!m_loaded) {
            return;
        }

        --*remaining;
        perfMark(trace, L"quadro desenhado");

        if (*remaining > 0) {
            return;
        }

        CompositionTarget::Rendering(m_renderingToken);
        m_renderingToken = {};
        done();
    });
}

}  // namespace Downloader
