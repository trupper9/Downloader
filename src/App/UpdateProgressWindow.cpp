#include "pch.h"

#include "UpdateProgressWindow.h"

#include <format>

#include "Localization.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 520;
constexpr int WINDOW_HEIGHT = 200;
constexpr double FULL_PERCENT = 100;
constexpr std::wstring_view UPDATE_GLYPH = L"";
constexpr std::wstring_view ERROR_GLYPH = L"";

WindowShellOptions shellOptions()
{
    return {.xamlResource = IDR_UPDATE_PROGRESS_WINDOW_XAML,
            .title = dl::tr("updateProgress.windowTitle"),
            .titleBarElement = L"UpdateProgressTitleBar",
            .width = WINDOW_WIDTH,
            .height = WINDOW_HEIGHT,
            .dialog = true,
            .fitHeight = true};
}

xaml::Visibility visibleWhen(bool isVisible)
{
    if (isVisible) {
        return xaml::Visibility::Visible;
    }

    return xaml::Visibility::Collapsed;
}

} // namespace

UpdateProgressWindow::UpdateProgressWindow(HICON icon, const dl::Settings& settings)
    : m_shell(shellOptions(), icon, settings)
{
    m_shell.element<controls::Button>(L"UpdateProgressHide").Click([this](auto&&, auto&&) { m_shell.dismiss(); });
    m_shell.element<controls::Button>(L"UpdateProgressRetry").Click([this](auto&&, auto&&) {
        if (m_retry) {
            m_retry();
        }
    });
}

void UpdateProgressWindow::open(const std::wstring& version, const dl::Settings& settings, std::function<void()> retry)
{
    m_retry = std::move(retry);
    m_shell.applyAppearance(settings);
    m_shell.element<controls::TextBlock>(L"UpdateProgressHeading").Text(dl::trf("updateProgress.heading", version));
    showDownloading(0);
    m_shell.present();
}

void UpdateProgressWindow::showDownloading(int percent)
{
    showWorking(true);
    showStatus(dl::tr("updateProgress.downloading"));
    const auto bar = m_shell.element<controls::ProgressBar>(L"UpdateProgressBar");
    bar.IsIndeterminate(percent <= 0);
    bar.Value(percent);
    m_shell.element<controls::TextBlock>(L"UpdateProgressPercent").Text(std::format(L"{}%", percent));
}

void UpdateProgressWindow::showPreparing()
{
    showWorking(true);
    showStatus(dl::tr("updateProgress.preparing"));
    const auto bar = m_shell.element<controls::ProgressBar>(L"UpdateProgressBar");
    bar.IsIndeterminate(false);
    bar.Value(FULL_PERCENT);
    m_shell.element<controls::TextBlock>(L"UpdateProgressPercent").Text(std::format(L"{}%", FULL_PERCENT));
}

void UpdateProgressWindow::showRestarting()
{
    showWorking(true);
    showStatus(dl::tr("updateProgress.restarting"));
    m_shell.element<controls::ProgressBar>(L"UpdateProgressBar").IsIndeterminate(true);
}

void UpdateProgressWindow::showFailed(const std::wstring& error)
{
    showWorking(false);
    showStatus(dl::trf("updateProgress.failed", error));
    const auto bar = m_shell.element<controls::ProgressBar>(L"UpdateProgressBar");
    bar.IsIndeterminate(false);
    bar.ShowError(true);
    m_shell.element<controls::TextBlock>(L"UpdateProgressPercent").Text(L"");
    m_shell.present();
}

void UpdateProgressWindow::showStatus(const std::wstring& status)
{
    const auto block = m_shell.element<controls::TextBlock>(L"UpdateProgressStatus");
    block.Text(status);
    controls::ToolTipService::SetToolTip(block, winrt::box_value(winrt::hstring(status)));
}

// While working: the update icon and a "Hide" button. After a failure: an error icon, "Try again"
// and "Close".
void UpdateProgressWindow::showWorking(bool isWorking)
{
    std::wstring_view glyph = ERROR_GLYPH;
    std::wstring hideText = dl::tr("updateProgress.close");

    if (isWorking) {
        glyph = UPDATE_GLYPH;
        hideText = dl::tr("updateProgress.hide");
    }

    m_shell.element<controls::FontIcon>(L"UpdateProgressIcon").Glyph(glyph);
    m_shell.element<controls::Button>(L"UpdateProgressHide").Content(winrt::box_value(winrt::hstring(hideText)));
    m_shell.element<controls::Button>(L"UpdateProgressRetry").Visibility(visibleWhen(!isWorking));
    m_shell.element<controls::ProgressBar>(L"UpdateProgressBar").ShowError(false);
}

} // namespace Downloader
