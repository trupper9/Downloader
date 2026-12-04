#include "pch.h"

#include "CompletedWindow.h"

#include "Shell.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 520;
constexpr int WINDOW_HEIGHT = 220;
constexpr std::wstring_view WINDOW_TITLE = L"Download concluído";

}  // namespace

CompletedWindow::CompletedWindow(const dl::DownloadProgress& progress, const dl::Settings& settings, HICON icon,
                                 Closed closed)
    : m_filePath(progress.filePath), m_closed(std::move(closed))
{
    using winrt::Microsoft::UI::Windowing::OverlappedPresenter;
    m_root = loadXaml(IDR_COMPLETED_WINDOW_XAML);
    m_window.Content(m_root);
    openWithoutFlash(m_window, m_root);
    m_window.Title(WINDOW_TITLE);
    m_window.ExtendsContentIntoTitleBar(true);
    m_window.SetTitleBar(findElement<winrt::Microsoft::UI::Xaml::UIElement>(m_root, L"CompletedTitleBar"));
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

    findElement<Controls::TextBlock>(m_root, L"CompletedName").Text(progress.fileName);
    findElement<Controls::TextBlock>(m_root, L"CompletedInfo")
        .Text(dl::formatBytes(progress.totalBytes.value_or(progress.receivedBytes)));
    findElement<Controls::TextBlock>(m_root, L"CompletedPath").Text(progress.filePath);

    const Controls::CheckBox dontShow = findElement<Controls::CheckBox>(m_root, L"CompletedDontShow");
    findElement<Controls::Button>(m_root, L"CompletedOpen").Click([this](auto&&, auto&&) {
        openWithShell(m_filePath);
        closeWithoutFlash(m_window);
    });
    findElement<Controls::Button>(m_root, L"CompletedFolder").Click([this](auto&&, auto&&) {
        showInExplorer(m_filePath);
        closeWithoutFlash(m_window);
    });
    findElement<Controls::Button>(m_root, L"CompletedClose").Click([this](auto&&, auto&&) { closeWithoutFlash(m_window); });
    m_window.Closed([this, dontShow](auto&&, auto&&) { m_closed(this, dontShow.IsChecked().Value()); });
}

CompletedWindow::~CompletedWindow() = default;

void CompletedWindow::show()
{
    bringToFront(m_window);
}

}  // namespace Downloader
