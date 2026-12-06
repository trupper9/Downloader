#include "pch.h"

#include "CompletedWindow.h"

#include "Localization.h"
#include "Shell.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 600;
constexpr int WINDOW_HEIGHT = 190;

WindowShellOptions shellOptions()
{
    return {.xamlResource = IDR_COMPLETED_WINDOW_XAML,
            .title = dl::tr("completed.title"),
            .titleBarElement = L"CompletedTitleBar",
            .width = WINDOW_WIDTH,
            .height = WINDOW_HEIGHT,
            .dialog = true,
            .fitHeight = true};
}

} // namespace

CompletedWindow::CompletedWindow(HICON icon, const dl::Settings& settings) : m_shell(shellOptions(), icon, settings)
{
    enableMiddleTrim(m_shell.element<controls::TextBlock>(L"CompletedName"));
    enableMiddleTrim(m_shell.element<controls::TextBlock>(L"CompletedPath"));
    m_shell.element<controls::Button>(L"CompletedOpen").Click([this](auto&&, auto&&) {
        openWithShell(m_filePath);
        m_shell.dismiss();
    });

    m_shell.element<controls::Button>(L"CompletedFolder").Click([this](auto&&, auto&&) {
        showInExplorer(m_filePath);
        m_shell.dismiss();
    });

    m_shell.element<controls::Button>(L"CompletedClose").Click([this](auto&&, auto&&) { m_shell.dismiss(); });
    m_shell.onDismissed([this] {
        const auto dontShow = m_shell.element<controls::CheckBox>(L"CompletedDontShow").IsChecked();

        if (m_closed) {
            const Closed closed = std::move(m_closed);
            m_closed = nullptr;
            closed(dontShow && dontShow.Value());
        }

        if (m_onClosed) {
            m_onClosed();
        }
    });
}

void CompletedWindow::open(const dl::DownloadProgress& progress, const dl::Settings& settings, Closed closed,
                           const std::shared_ptr<PerfTrace>& trace)
{
    m_filePath = progress.filePath;
    m_closed = std::move(closed);
    m_shell.applyAppearance(settings);
    setMiddleTrimmed(m_shell.element<controls::TextBlock>(L"CompletedName"), progress.fileName);
    m_shell.element<controls::FontIcon>(L"CompletedIcon").Glyph(fileTypeGlyph(progress.fileName));
    m_shell.element<controls::TextBlock>(L"CompletedInfo")
        .Text(dl::formatBytes(progress.totalBytes.value_or(progress.receivedBytes)));
    setMiddleTrimmed(m_shell.element<controls::TextBlock>(L"CompletedPath"), progress.filePath);
    m_shell.element<controls::CheckBox>(L"CompletedDontShow").IsChecked(false);
    perfMark(trace, L"data filled in");
    m_shell.present(trace);
}

void CompletedWindow::prewarm()
{
    m_shell.prewarm();
}

void CompletedWindow::onClosed(std::function<void()> callback)
{
    m_onClosed = std::move(callback);
}

} // namespace Downloader
