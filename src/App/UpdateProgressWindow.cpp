#include "pch.h"

#include "UpdateProgressWindow.h"

#include "Localization.h"
#include "resource.h"

#include <format>

namespace Downloader {

namespace {

namespace Xaml = winrt::Microsoft::UI::Xaml;
namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 520;
constexpr int WINDOW_HEIGHT = 200;
constexpr double FULL_PERCENT = 100;
constexpr std::wstring_view UPDATE_GLYPH = L"";
constexpr std::wstring_view ERROR_GLYPH = L"";

WindowShellOptions shellOptions()
{
    return {IDR_UPDATE_PROGRESS_WINDOW_XAML, dl::tr("updateProgress.windowTitle"), L"UpdateProgressTitleBar",
            WINDOW_WIDTH, WINDOW_HEIGHT, true, true};
}

Xaml::Visibility visibleWhen(bool isVisible)
{
    if (isVisible) {
        return Xaml::Visibility::Visible;
    }

    return Xaml::Visibility::Collapsed;
}

}  // namespace

UpdateProgressWindow::UpdateProgressWindow(HICON icon, const dl::Settings& settings)
    : m_shell(shellOptions(), icon, settings)
{
    m_shell.element<Controls::Button>(L"UpdateProgressHide").Click([this](auto&&, auto&&) { m_shell.dismiss(); });
    m_shell.element<Controls::Button>(L"UpdateProgressRetry").Click([this](auto&&, auto&&) {
        if (m_retry) {
            m_retry();
        }
    });
}

void UpdateProgressWindow::open(const std::wstring& version, const dl::Settings& settings, std::function<void()> retry)
{
    m_retry = std::move(retry);
    m_shell.applyAppearance(settings);
    m_shell.element<Controls::TextBlock>(L"UpdateProgressHeading").Text(dl::trf("updateProgress.heading", version));
    showDownloading(0);
    m_shell.present();
}

void UpdateProgressWindow::showDownloading(int percent)
{
    showWorking(true);
    showStatus(dl::tr("updateProgress.downloading"));
    const auto bar = m_shell.element<Controls::ProgressBar>(L"UpdateProgressBar");
    bar.IsIndeterminate(percent <= 0);
    bar.Value(percent);
    m_shell.element<Controls::TextBlock>(L"UpdateProgressPercent").Text(std::format(L"{}%", percent));
}

void UpdateProgressWindow::showPreparing()
{
    showWorking(true);
    showStatus(dl::tr("updateProgress.preparing"));
    const auto bar = m_shell.element<Controls::ProgressBar>(L"UpdateProgressBar");
    bar.IsIndeterminate(false);
    bar.Value(FULL_PERCENT);
    m_shell.element<Controls::TextBlock>(L"UpdateProgressPercent").Text(std::format(L"{}%", FULL_PERCENT));
}

void UpdateProgressWindow::showRestarting()
{
    showWorking(true);
    showStatus(dl::tr("updateProgress.restarting"));
    m_shell.element<Controls::ProgressBar>(L"UpdateProgressBar").IsIndeterminate(true);
}

void UpdateProgressWindow::showFailed(const std::wstring& error)
{
    showWorking(false);
    showStatus(dl::trf("updateProgress.failed", error));
    const auto bar = m_shell.element<Controls::ProgressBar>(L"UpdateProgressBar");
    bar.IsIndeterminate(false);
    bar.ShowError(true);
    m_shell.element<Controls::TextBlock>(L"UpdateProgressPercent").Text(L"");
    m_shell.present();
}

void UpdateProgressWindow::showStatus(const std::wstring& status)
{
    const auto block = m_shell.element<Controls::TextBlock>(L"UpdateProgressStatus");
    block.Text(status);
    Controls::ToolTipService::SetToolTip(block, winrt::box_value(winrt::hstring(status)));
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

    m_shell.element<Controls::FontIcon>(L"UpdateProgressIcon").Glyph(glyph);
    m_shell.element<Controls::Button>(L"UpdateProgressHide").Content(winrt::box_value(winrt::hstring(hideText)));
    m_shell.element<Controls::Button>(L"UpdateProgressRetry").Visibility(visibleWhen(!isWorking));
    m_shell.element<Controls::ProgressBar>(L"UpdateProgressBar").ShowError(false);
}

}  // namespace Downloader
