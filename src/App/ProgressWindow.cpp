#include "pch.h"

#include "ProgressWindow.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "Localization.h"
#include "ProgressText.h"
#include "Shell.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace shapes = winrt::Microsoft::UI::Xaml::Shapes;

constexpr int WINDOW_WIDTH = 660;
constexpr int WINDOW_HEIGHT = 560;
constexpr int COMPACT_HEIGHT = 380;
constexpr uint64_t BYTES_PER_KILOBYTE = 1024;
constexpr double MIN_SPEED_FOR_ESTIMATE = 1.0;
constexpr double PERCENT = 100.0;
constexpr double NUMBER_COLUMN = 24.0;
constexpr double RECEIVED_COLUMN = 170.0;
constexpr double COLUMN_SPACING = 12.0;
constexpr double PART_BAR_HEIGHT = 6.0;

WindowShellOptions shellOptions()
{
    return {.xamlResource = IDR_PROGRESS_WINDOW_XAML,
            .title = dl::tr("progress.windowTitle"),
            .titleBarElement = L"ProgressTitleBar",
            .width = WINDOW_WIDTH,
            .height = WINDOW_HEIGHT,
            .dialog = false,
            .fitHeight = true};
}

xaml::Visibility visibleWhen(bool visible)
{
    if (visible) {
        return xaml::Visibility::Visible;
    }

    return xaml::Visibility::Collapsed;
}

std::wstring resumableText(bool value)
{
    if (value) {
        return dl::tr("progress.canResume");
    }

    return dl::tr("progress.cannotResume");
}

std::wstring percentText(const dl::DownloadProgress& progress)
{
    if (!progress.totalBytes) {
        return L"—";
    }

    return std::format(L"{}%", std::lround(percentDone(progress)));
}

std::wstring sizeText(const dl::DownloadProgress& progress)
{
    if (!progress.totalBytes) {
        return dl::tr("progress.unknown");
    }

    return dl::formatBytes(*progress.totalBytes);
}

std::wstring receivedText(const dl::DownloadProgress& progress)
{
    std::wstring received = dl::formatBytes(progress.receivedBytes);

    if (!progress.totalBytes) {
        return received;
    }

    return dl::trf("progress.of", received, dl::formatBytes(*progress.totalBytes));
}

std::wstring timeLeftText(const dl::DownloadProgress& progress)
{
    const bool estimable = progress.status == dl::DownloadStatus::Downloading && progress.totalBytes &&
                           progress.bytesPerSecond >= MIN_SPEED_FOR_ESTIMATE &&
                           progress.receivedBytes < *progress.totalBytes;

    if (!estimable) {
        return L"—";
    }

    const double seconds = static_cast<double>(*progress.totalBytes - progress.receivedBytes) / progress.bytesPerSecond;

    return dl::formatDuration(static_cast<uint64_t>(seconds));
}

std::wstring statusLine(const dl::DownloadProgress& progress)
{
    if (progress.status == dl::DownloadStatus::Failed && !progress.error.empty()) {
        return dl::statusLabel(progress.status) + L": " + progress.error;
    }

    return dl::statusLabel(progress.status);
}

controls::TextBlock cell(const std::wstring& text, int column)
{
    controls::TextBlock block;
    block.Text(text);
    block.TextWrapping(xaml::TextWrapping::Wrap);
    block.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(block, column);

    return block;
}

double partPercent(const dl::Segment& segment)
{
    if (segment.end == dl::UNKNOWN_END || segment.end <= segment.start) {
        return 0;
    }

    return PERCENT * static_cast<double>(segment.position - segment.start) /
           static_cast<double>(segment.end - segment.start);
}

// Row for one connection: number, a small bar for its part and how much came in. What the connection
// is doing (receiving or waiting) goes in the tooltip.
controls::Grid partRow(size_t number, const dl::Segment& segment)
{
    controls::Grid row;
    row.ColumnSpacing(COLUMN_SPACING);

    for (const xaml::GridLength width :
         {xaml::GridLength{.Value = NUMBER_COLUMN, .GridUnitType = xaml::GridUnitType::Pixel},
          xaml::GridLength{.Value = 1, .GridUnitType = xaml::GridUnitType::Star},
          xaml::GridLength{.Value = RECEIVED_COLUMN, .GridUnitType = xaml::GridUnitType::Pixel}}) {
        controls::ColumnDefinition const column;
        column.Width(width);
        row.ColumnDefinitions().Append(column);
    }

    std::wstring info = dl::tr("progress.partWaiting");

    if (segment.owner != dl::NO_OWNER) {
        info = dl::tr("progress.partReceiving");
    }

    std::wstring received = dl::formatBytes(segment.position - segment.start);

    if (segment.end != dl::UNKNOWN_END) {
        received = dl::trf("progress.of", received, dl::formatBytes(segment.end - segment.start));
    }

    controls::ProgressBar const bar;
    bar.Maximum(PERCENT);
    bar.Value(partPercent(segment));
    bar.MinHeight(PART_BAR_HEIGHT);
    bar.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(bar, 1);

    controls::TextBlock const amount = cell(received, 2);
    amount.TextAlignment(xaml::TextAlignment::Right);
    amount.Opacity(0.8);

    row.Children().Append(cell(std::to_wstring(number), 0));
    row.Children().Append(bar);
    row.Children().Append(amount);
    controls::ToolTipService::SetToolTip(row, winrt::box_value(winrt::hstring(info)));

    return row;
}

void addDoneRange(const controls::Canvas& canvas, double left, double right)
{
    if (right <= left) {
        return;
    }

    shapes::Rectangle const done;
    done.Width(std::max(1.0, right - left));
    done.Height(canvas.ActualHeight());
    done.Fill(xaml::Application::Current()
                  .Resources()
                  .Lookup(winrt::box_value(L"AccentFillColorDefaultBrush"))
                  .as<xaml::Media::Brush>());
    controls::Canvas::SetLeft(done, left);
    canvas.Children().Append(done);
}

// What came in is everything outside the pending ranges (from `position` to `end` of each part):
// paints those ranges with the accent color over the neutral background of the bar.
void drawDoneRanges(const controls::Canvas& canvas, const dl::DownloadProgress& progress, double width)
{
    const auto total = static_cast<double>(*progress.totalBytes);
    std::vector<std::pair<uint64_t, uint64_t>> missing;
    missing.reserve(progress.segments.size());

    for (const dl::Segment& segment : progress.segments) {
        missing.emplace_back(segment.position, std::min<uint64_t>(segment.end, *progress.totalBytes));
    }

    std::ranges::sort(missing);
    uint64_t cursor = 0;

    for (const auto& [start, end] : missing) {
        addDoneRange(canvas, width * static_cast<double>(cursor) / total, width * static_cast<double>(start) / total);
        cursor = std::max(cursor, end);
    }

    addDoneRange(canvas, width * static_cast<double>(cursor) / total, width);
}

} // namespace

ProgressWindow::ProgressWindow(HICON icon, const dl::Settings& settings, Actions actions)
    : m_shell(shellOptions(), icon, settings), m_actions(std::move(actions))
{
    bindControls();
    enableMiddleTrim(element<controls::TextBlock>(L"ProgressName"));
    enableMiddleTrim(element<controls::TextBlock>(L"ProgressUrl"));

    m_shell.onDismissed([this] {
        if (m_onClosed) {
            m_onClosed();
        }
    });
}

template <typename Element>
Element ProgressWindow::element(std::wstring_view name) const
{
    return m_shell.element<Element>(name);
}

void ProgressWindow::bindControls()
{
    element<controls::Primitives::ButtonBase>(L"ProgressDetailsButton").Click([this](auto&&, auto&&) {
        setDetailsVisible(!m_detailsVisible);
    });

    element<controls::Button>(L"ProgressPauseButton").Click([this](auto&&, auto&&) {
        if (dl::isActive(m_progress.status) || m_progress.status == dl::DownloadStatus::Queued) {
            m_actions.pause(m_id);
            return;
        }

        m_actions.resume(m_id);
    });

    // Cancel stops the download (it stays in the list to resume later) and closes the window.
    element<controls::Button>(L"ProgressCancelButton").Click([this](auto&&, auto&&) {
        m_actions.pause(m_id);
        m_shell.dismiss();
    });

    m_shell.window().Activated([this](auto&&, const xaml::WindowActivatedEventArgs& args) {
        if (!m_focusPending || args.WindowActivationState() == xaml::WindowActivationState::Deactivated) {
            return;
        }

        m_focusPending = false;
        focusPauseButton();
    });

    element<controls::ToggleSwitch>(L"ProgressLimitSwitch").Toggled([this](auto&&, auto&&) { applySpeedLimit(); });
    element<controls::NumberBox>(L"ProgressLimitBox").ValueChanged([this](auto&&, auto&&) { applySpeedLimit(); });
}

void ProgressWindow::open(const dl::DownloadEntry& entry, const dl::Settings& settings)
{
    m_id = entry.id;
    m_progress = {};
    m_loading = true;
    m_shell.applyAppearance(settings);
    setMiddleTrimmed(element<controls::TextBlock>(L"ProgressUrl"), entry.request.url);

    const uint64_t limit = entry.request.speedLimit;
    element<controls::ToggleSwitch>(L"ProgressLimitSwitch").IsOn(limit > 0);

    if (limit > 0) {
        const uint64_t limitKilobytes = limit / BYTES_PER_KILOBYTE;
        element<controls::NumberBox>(L"ProgressLimitBox").Value(static_cast<double>(limitKilobytes));
    }

    element<controls::CheckBox>(L"ProgressOpenFile").IsChecked(false);
    element<controls::CheckBox>(L"ProgressOpenFolder").IsChecked(false);
    element<controls::CheckBox>(L"ProgressCloseWhenDone").IsChecked(true);
    m_loading = false;

    setDetailsVisible(true);
    update(entry.progress);
    m_focusPending = true;
    m_shell.present();
}

// When it shows again, WinUI gives focus back to the last focused element (the speed limit, for
// example): the reused window always comes back with focus on Pause.
void ProgressWindow::focusPauseButton()
{
    element<controls::Button>(L"ProgressPauseButton").Focus(xaml::FocusState::Programmatic);
}

void ProgressWindow::update(const dl::DownloadProgress& progress)
{
    const dl::DownloadStatus previous = m_progress.status;
    m_progress = progress;
    showTitle(progress);
    showNumbers(progress);
    showParts(progress);
    showPauseButton(progress);

    if (previous != dl::DownloadStatus::Completed) {
        finishIfCompleted(progress);
    }
}

void ProgressWindow::focus()
{
    m_shell.present();
}

uint64_t ProgressWindow::downloadId() const
{
    return m_id;
}

bool ProgressWindow::isOpen() const
{
    return m_shell.isVisible();
}

void ProgressWindow::prewarm()
{
    m_shell.prewarm();
}

void ProgressWindow::onClosed(std::function<void()> callback)
{
    m_onClosed = std::move(callback);
}

// Without the connections the window keeps only the numbers and the bar, and is shorter.
void ProgressWindow::setDetailsVisible(bool visible)
{
    m_detailsVisible = visible;
    element<xaml::UIElement>(L"ProgressDetails").Visibility(visibleWhen(visible));
    element<controls::Primitives::ButtonBase>(L"ProgressDetailsButton")
        .Content(winrt::box_value(winrt::hstring(dl::tr("progress.showDetails"))));
    m_shell.fitToContent(COMPACT_HEIGHT);

    if (visible) {
        element<controls::Primitives::ButtonBase>(L"ProgressDetailsButton")
            .Content(winrt::box_value(winrt::hstring(dl::tr("progress.hideDetails"))));
        m_shell.fitToContent(WINDOW_HEIGHT);
    }
}

void ProgressWindow::applySpeedLimit()
{
    if (m_loading || !m_actions.setSpeedLimit) {
        return;
    }

    const auto box = element<controls::NumberBox>(L"ProgressLimitBox");
    const bool limited = element<controls::ToggleSwitch>(L"ProgressLimitSwitch").IsOn();
    box.IsEnabled(limited);
    uint64_t bytesPerSecond = 0;

    if (limited && !std::isnan(box.Value()) && box.Value() > 0) {
        bytesPerSecond = static_cast<uint64_t>(box.Value()) * BYTES_PER_KILOBYTE;
    }

    m_actions.setSpeedLimit(m_id, bytesPerSecond);
}

void ProgressWindow::showTitle(const dl::DownloadProgress& progress)
{
    std::wstring title = progress.fileName;

    if (progress.totalBytes && progress.status != dl::DownloadStatus::Completed) {
        title = std::format(L"{}% {}", std::lround(percentDone(progress)), progress.fileName);
    }

    setMiddleTrimmed(element<controls::TextBlock>(L"ProgressName"), progress.fileName);
    element<controls::FontIcon>(L"ProgressIcon").Glyph(fileTypeGlyph(progress.fileName));
    m_shell.window().Title(title);
}

void ProgressWindow::showNumbers(const dl::DownloadProgress& progress)
{
    // Two lines reserved for the status; a longer error message shows in full in the tooltip.
    const std::wstring status = statusLine(progress);
    const auto statusBlock = element<controls::TextBlock>(L"ProgressStatus");

    if (statusBlock.Text() != status) {
        statusBlock.Text(status);
        controls::ToolTipService::SetToolTip(statusBlock, winrt::box_value(winrt::hstring(status)));
    }

    element<controls::TextBlock>(L"ProgressSize").Text(sizeText(progress));
    element<controls::TextBlock>(L"ProgressReceived").Text(receivedText(progress));
    element<controls::TextBlock>(L"ProgressSpeed")
        .Text(dl::formatBytes(static_cast<uint64_t>(progress.bytesPerSecond)) + L"/s");
    element<controls::TextBlock>(L"ProgressTimeLeft").Text(timeLeftText(progress));
    element<controls::TextBlock>(L"ProgressResumable").Text(resumableText(progress.resumable));
    element<controls::TextBlock>(L"ProgressPercent").Text(percentText(progress));

    // Without a known size the parts cannot be drawn: the bar stays indeterminate.
    const bool known = progress.totalBytes.has_value();
    const auto bar = element<controls::ProgressBar>(L"ProgressBarTotal");
    bar.Visibility(visibleWhen(!known));
    bar.IsIndeterminate(!known && dl::isActive(progress.status));
    bar.Value(percentDone(progress));
    element<xaml::UIElement>(L"PartsTrack").Visibility(visibleWhen(known));
}

// Main bar: what came in is highlighted and each pending part shows as the stretch still
// missing, so you can see the connections "eating" the file from several points at once.
void ProgressWindow::showParts(const dl::DownloadProgress& progress)
{
    const auto canvas = element<controls::Canvas>(L"PartsCanvas");
    const auto list = element<controls::StackPanel>(L"PartsList");
    canvas.Children().Clear();
    list.Children().Clear();
    element<controls::TextBlock>(L"PartsCaption").Text(dl::trf("progress.parts", progress.connections));

    const double width = canvas.ActualWidth();
    const bool drawable = progress.totalBytes && *progress.totalBytes > 0 && width > 0;

    if (drawable) {
        drawDoneRanges(canvas, progress, width);
    }

    size_t number = 1;

    for (const dl::Segment& segment : progress.segments) {
        list.Children().Append(partRow(number, segment));
        ++number;
    }
}

void ProgressWindow::showPauseButton(const dl::DownloadProgress& progress)
{
    const auto button = element<controls::Button>(L"ProgressPauseButton");
    const bool running = dl::isActive(progress.status) || progress.status == dl::DownloadStatus::Queued;
    button.Content(winrt::box_value(winrt::hstring(dl::tr("progress.resumeButton"))));

    if (running) {
        button.Content(winrt::box_value(winrt::hstring(dl::tr("progress.pause"))));
    }

    button.IsEnabled(progress.status != dl::DownloadStatus::Completed);
    element<controls::Button>(L"ProgressCancelButton").IsEnabled(running);
}

void ProgressWindow::finishIfCompleted(const dl::DownloadProgress& progress)
{
    if (progress.status != dl::DownloadStatus::Completed || !isOpen()) {
        return;
    }

    const auto checked = [this](std::wstring_view name) {
        const auto value = element<controls::CheckBox>(name).IsChecked();
        return value && value.Value();
    };

    if (checked(L"ProgressOpenFile")) {
        openWithShell(progress.filePath);
    }

    if (checked(L"ProgressOpenFolder")) {
        showInExplorer(progress.filePath);
    }

    if (checked(L"ProgressCloseWhenDone")) {
        m_shell.dismiss();
    }
}

} // namespace Downloader
