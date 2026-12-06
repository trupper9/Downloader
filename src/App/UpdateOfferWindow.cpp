#include "pch.h"

#include "UpdateOfferWindow.h"

#include "Localization.h"
#include "ReleaseNotes.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 580;
constexpr int WINDOW_HEIGHT = 560;
constexpr double BULLET_COLUMN_WIDTH = 16;
constexpr std::wstring_view BULLET = L"•";

WindowShellOptions shellOptions()
{
    return {.xamlResource = IDR_UPDATE_OFFER_WINDOW_XAML,
            .title = dl::tr("updateOffer.windowTitle"),
            .titleBarElement = L"UpdateOfferTitleBar",
            .width = WINDOW_WIDTH,
            .height = WINDOW_HEIGHT,
            .dialog = true,
            .fitHeight = false};
}

xaml::Style namedStyle(std::wstring_view name)
{
    return xaml::Application::Current().Resources().Lookup(winrt::box_value(winrt::hstring(name))).as<xaml::Style>();
}

controls::TextBlock wrappedText(const std::wstring& text)
{
    controls::TextBlock block;
    block.Text(text);
    block.TextWrapping(xaml::TextWrapping::Wrap);
    block.IsTextSelectionEnabled(true);

    return block;
}

xaml::UIElement bulletRow(const std::wstring& text)
{
    controls::Grid const row;
    controls::ColumnDefinition const bulletColumn;
    bulletColumn.Width(xaml::GridLengthHelper::FromPixels(BULLET_COLUMN_WIDTH));
    row.ColumnDefinitions().Append(bulletColumn);
    row.ColumnDefinitions().Append(controls::ColumnDefinition());
    const controls::TextBlock bullet = wrappedText(std::wstring(BULLET));
    const controls::TextBlock body = wrappedText(text);
    controls::Grid::SetColumn(body, 1);
    row.Children().Append(bullet);
    row.Children().Append(body);

    return row;
}

xaml::UIElement noteElement(const dl::NoteLine& note)
{
    if (note.kind == dl::NoteKind::Bullet) {
        return bulletRow(note.text);
    }

    controls::TextBlock const block = wrappedText(note.text);

    if (note.kind == dl::NoteKind::Heading) {
        block.Style(namedStyle(L"BodyStrongTextBlockStyle"));
    }

    return block;
}

} // namespace

UpdateOfferWindow::UpdateOfferWindow(HICON icon, const dl::Settings& settings) : m_shell(shellOptions(), icon, settings)
{
    m_shell.element<controls::Button>(L"UpdateOfferLater").Click([this](auto&&, auto&&) { m_shell.dismiss(); });
    m_shell.element<controls::Button>(L"UpdateOfferAccept").Click([this](auto&&, auto&&) {
        const std::function<void()> accepted = m_accepted;
        m_shell.dismiss();

        if (accepted) {
            accepted();
        }
    });
}

void UpdateOfferWindow::open(const UpdateOffer& offer, const std::wstring& currentVersion, const dl::Settings& settings,
                             std::function<void()> accepted)
{
    m_accepted = std::move(accepted);
    m_shell.applyAppearance(settings);
    m_shell.element<controls::TextBlock>(L"UpdateOfferHeading").Text(dl::trf("updateOffer.heading", offer.version));
    m_shell.element<controls::TextBlock>(L"UpdateOfferCurrent").Text(dl::trf("updateOffer.current", currentVersion));
    showNotes(offer.notes);
    m_shell.present();
}

bool UpdateOfferWindow::isVisible() const
{
    return m_shell.isVisible();
}

void UpdateOfferWindow::showNotes(const std::wstring& markdown)
{
    const auto panel = m_shell.element<controls::StackPanel>(L"UpdateOfferNotes");
    panel.Children().Clear();
    const std::vector<dl::NoteLine> notes = dl::parseReleaseNotes(markdown);

    for (const dl::NoteLine& note : notes) {
        panel.Children().Append(noteElement(note));
    }

    if (notes.empty()) {
        panel.Children().Append(wrappedText(dl::tr("updateOffer.noNotes")));
    }
}

} // namespace Downloader
