#include "pch.h"

#include "BrowserOfferWindow.h"

#include "Localization.h"
#include "WindowHelpers.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 520;
constexpr int WINDOW_HEIGHT = 240;

WindowShellOptions shellOptions()
{
    return {.xamlResource = IDR_BROWSER_OFFER_WINDOW_XAML,
            .title = dl::tr("browserOffer.title"),
            .titleBarElement = L"BrowserOfferTitleBar",
            .width = WINDOW_WIDTH,
            .height = WINDOW_HEIGHT,
            .dialog = true,
            .fitHeight = true};
}

} // namespace

BrowserOfferWindow::BrowserOfferWindow(HICON icon, const dl::Settings& settings)
    : m_shell(shellOptions(), icon, settings)
{
    enableMiddleTrim(m_shell.element<controls::TextBlock>(L"BrowserOfferLink"));
    m_shell.element<controls::Button>(L"BrowserOfferYes").Click([this](auto&&, auto&&) { decide(true); });
    m_shell.element<controls::Button>(L"BrowserOfferNo").Click([this](auto&&, auto&&) { decide(false); });
    // Closing with X (or Esc) counts as "Not now".
    m_shell.onDismissed([this] { decide(false); });
}

void BrowserOfferWindow::open(const std::wstring& link, const dl::Settings& settings, Decided decided)
{
    m_decided = std::move(decided);
    m_shell.applyAppearance(settings);
    setMiddleTrimmed(m_shell.element<controls::TextBlock>(L"BrowserOfferLink"), link);
    m_shell.present(nullptr);
}

// Hands over the answer only once per opening and hides the window.
void BrowserOfferWindow::decide(bool useBrowser)
{
    if (!m_decided) {
        return;
    }

    const Decided decided = std::move(m_decided);
    m_decided = nullptr;
    decided(useBrowser);
    m_shell.dismiss();
}

} // namespace Downloader
