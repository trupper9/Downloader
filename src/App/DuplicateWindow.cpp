#include "pch.h"

#include "DuplicateWindow.h"

#include "Localization.h"
#include "WindowHelpers.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 600;
constexpr int WINDOW_HEIGHT = 300;

WindowShellOptions shellOptions()
{
    return {IDR_DUPLICATE_WINDOW_XAML, dl::tr("duplicate.title"), L"DuplicateTitleBar", WINDOW_WIDTH, WINDOW_HEIGHT,
            true, true};
}

bool isChecked(const Controls::RadioButton& button)
{
    const auto checked = button.IsChecked();
    return checked && checked.Value();
}

}  // namespace

DuplicateWindow::DuplicateWindow(HICON icon, const dl::Settings& settings)
    : m_shell(shellOptions(), icon, settings)
{
    enableMiddleTrim(m_shell.element<Controls::TextBlock>(L"DuplicateUrl"));
    m_shell.element<Controls::Button>(L"DuplicateOk").Click([this](auto&&, auto&&) { decide(selected()); });
    m_shell.element<Controls::Button>(L"DuplicateCancel").Click([this](auto&&, auto&&) { decide(std::nullopt); });
    // Closing with X (or Esc) counts as Cancel.
    m_shell.onDismissed([this] {
        decide(std::nullopt);

        if (m_onClosed) {
            m_onClosed();
        }
    });
}

void DuplicateWindow::open(const std::wstring& url, const dl::Settings& settings, Decided decided,
                           const std::shared_ptr<PerfTrace>& trace)
{
    m_decided = std::move(decided);
    m_shell.applyAppearance(settings);
    setMiddleTrimmed(m_shell.element<Controls::TextBlock>(L"DuplicateUrl"), url);
    // The suggested option is to overwrite the existing file.
    m_shell.element<Controls::RadioButton>(L"DuplicateOverwrite").IsChecked(true);
    m_shell.element<Controls::CheckBox>(L"DuplicateRemember").IsChecked(false);
    perfMark(trace, L"dados preenchidos");
    m_shell.present(trace);
}

void DuplicateWindow::prewarm()
{
    m_shell.prewarm();
}

void DuplicateWindow::onClosed(std::function<void()> callback)
{
    m_onClosed = std::move(callback);
}

// Hands over the choice only once per opening and hides the window.
void DuplicateWindow::decide(std::optional<dl::DuplicatePolicy> choice)
{
    if (!m_decided) {
        return;
    }

    const Decided decided = std::move(m_decided);
    m_decided = nullptr;
    const auto remember = m_shell.element<Controls::CheckBox>(L"DuplicateRemember").IsChecked();
    decided(choice, choice.has_value() && remember && remember.Value());
    m_shell.dismiss();
}

dl::DuplicatePolicy DuplicateWindow::selected() const
{
    if (isChecked(m_shell.element<Controls::RadioButton>(L"DuplicateRename"))) {
        return dl::DuplicatePolicy::Rename;
    }

    if (isChecked(m_shell.element<Controls::RadioButton>(L"DuplicateShow"))) {
        return dl::DuplicatePolicy::ShowExisting;
    }

    return dl::DuplicatePolicy::Overwrite;
}

}  // namespace Downloader
