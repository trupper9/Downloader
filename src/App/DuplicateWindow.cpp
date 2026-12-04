#include "pch.h"

#include "DuplicateWindow.h"

#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 560;
constexpr int WINDOW_HEIGHT = 330;
constexpr std::wstring_view WINDOW_TITLE = L"Link de download duplicado";

bool isChecked(const Controls::RadioButton& button)
{
    const auto checked = button.IsChecked();
    return checked && checked.Value();
}

}  // namespace

DuplicateWindow::DuplicateWindow(const std::wstring& url, const dl::Settings& settings, HICON icon, Decided decided)
    : m_decided(std::move(decided))
{
    using winrt::Microsoft::UI::Windowing::OverlappedPresenter;
    m_root = loadXaml(IDR_DUPLICATE_WINDOW_XAML);
    m_window.Content(m_root);
    openWithoutFlash(m_window, m_root);
    m_window.Title(WINDOW_TITLE);
    m_window.ExtendsContentIntoTitleBar(true);
    m_window.SetTitleBar(findElement<winrt::Microsoft::UI::Xaml::UIElement>(m_root, L"DuplicateTitleBar"));
    const OverlappedPresenter presenter = OverlappedPresenter::Create();
    presenter.IsResizable(false);
    presenter.IsMaximizable(false);
    presenter.IsMinimizable(false);
    presenter.IsAlwaysOnTop(true);
    m_window.AppWindow().SetPresenter(presenter);
    setWindowIcon(m_window, icon);
    resizeForDpi(m_window, WINDOW_WIDTH, WINDOW_HEIGHT);
    centerOnScreen(m_window);
    m_glass = std::make_unique<GlassBackdrop>(m_window, m_root);
    m_glass->apply(settings);

    findElement<Controls::TextBox>(m_root, L"DuplicateUrl").Text(url);
    // A opção sugerida é sobrepor o arquivo existente.
    findElement<Controls::RadioButton>(m_root, L"DuplicateOverwrite").IsChecked(true);
    findElement<Controls::Button>(m_root, L"DuplicateOk").Click([this](auto&&, auto&&) {
        decide(selected());
        closeWithoutFlash(m_window);
    });
    findElement<Controls::Button>(m_root, L"DuplicateCancel").Click([this](auto&&, auto&&) {
        decide(std::nullopt);
        closeWithoutFlash(m_window);
    });
    // Fechar pelo X conta como Cancelar (a janela já está fechando: não chama Close de novo).
    m_window.Closed([this](auto&&, auto&&) { decide(std::nullopt); });
}

DuplicateWindow::~DuplicateWindow() = default;

void DuplicateWindow::show()
{
    bringToFront(m_window);
}

void DuplicateWindow::decide(std::optional<dl::DuplicatePolicy> choice)
{
    if (m_decidedOnce) {
        return;
    }
    m_decidedOnce = true;
    const auto remember = findElement<Controls::CheckBox>(m_root, L"DuplicateRemember").IsChecked();
    const bool rememberChoice = choice.has_value() && remember && remember.Value();
    m_decided(this, choice, rememberChoice);
}

dl::DuplicatePolicy DuplicateWindow::selected() const
{
    if (isChecked(findElement<Controls::RadioButton>(m_root, L"DuplicateRename"))) {
        return dl::DuplicatePolicy::Rename;
    }
    if (isChecked(findElement<Controls::RadioButton>(m_root, L"DuplicateShow"))) {
        return dl::DuplicatePolicy::ShowExisting;
    }
    return dl::DuplicatePolicy::Overwrite;
}

}  // namespace Downloader
