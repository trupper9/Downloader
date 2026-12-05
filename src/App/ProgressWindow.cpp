#include "pch.h"

#include "ProgressWindow.h"

#include "Localization.h"
#include "ProgressText.h"
#include "Shell.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "resource.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Downloader {

namespace {

namespace Xaml = winrt::Microsoft::UI::Xaml;
namespace Controls = winrt::Microsoft::UI::Xaml::Controls;
namespace Shapes = winrt::Microsoft::UI::Xaml::Shapes;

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
    return {IDR_PROGRESS_WINDOW_XAML, dl::tr("progress.windowTitle"), L"ProgressTitleBar", WINDOW_WIDTH, WINDOW_HEIGHT, false, true};
}

Xaml::Visibility visibleWhen(bool visible)
{
    if (visible) {
        return Xaml::Visibility::Visible;
    }

    return Xaml::Visibility::Collapsed;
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
    const std::wstring received = dl::formatBytes(progress.receivedBytes);

    if (!progress.totalBytes) {
        return received;
    }

    return dl::trf("progress.of", received, dl::formatBytes(*progress.totalBytes));
}

std::wstring timeLeftText(const dl::DownloadProgress& progress)
{
    const bool estimable = progress.status == dl::DownloadStatus::Downloading && progress.totalBytes &&
                           progress.bytesPerSecond >= MIN_SPEED_FOR_ESTIMATE && progress.receivedBytes < *progress.totalBytes;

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

Controls::TextBlock cell(const std::wstring& text, int column)
{
    Controls::TextBlock block;
    block.Text(text);
    block.TextWrapping(Xaml::TextWrapping::Wrap);
    block.VerticalAlignment(Xaml::VerticalAlignment::Center);
    Controls::Grid::SetColumn(block, column);

    return block;
}

double partPercent(const dl::Segment& segment)
{
    if (segment.end == dl::UNKNOWN_END || segment.end <= segment.start) {
        return 0;
    }

    return PERCENT * static_cast<double>(segment.position - segment.start) / static_cast<double>(segment.end - segment.start);
}

// Linha de uma conexão: número, uma barrinha da parte dela e quanto já veio. O que a conexão está
// fazendo (recebendo ou esperando) fica na dica.
Controls::Grid partRow(size_t number, const dl::Segment& segment)
{
    Controls::Grid row;
    row.ColumnSpacing(COLUMN_SPACING);

    for (const Xaml::GridLength width : {Xaml::GridLength{NUMBER_COLUMN, Xaml::GridUnitType::Pixel},
                                         Xaml::GridLength{1, Xaml::GridUnitType::Star},
                                         Xaml::GridLength{RECEIVED_COLUMN, Xaml::GridUnitType::Pixel}}) {
        Controls::ColumnDefinition column;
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

    Controls::ProgressBar bar;
    bar.Maximum(PERCENT);
    bar.Value(partPercent(segment));
    bar.MinHeight(PART_BAR_HEIGHT);
    bar.VerticalAlignment(Xaml::VerticalAlignment::Center);
    Controls::Grid::SetColumn(bar, 1);

    Controls::TextBlock amount = cell(received, 2);
    amount.TextAlignment(Xaml::TextAlignment::Right);
    amount.Opacity(0.8);

    row.Children().Append(cell(std::to_wstring(number), 0));
    row.Children().Append(bar);
    row.Children().Append(amount);
    Controls::ToolTipService::SetToolTip(row, winrt::box_value(winrt::hstring(info)));

    return row;
}

void addDoneRange(const Controls::Canvas& canvas, double left, double right)
{
    if (right <= left) {
        return;
    }

    Shapes::Rectangle done;
    done.Width(std::max(1.0, right - left));
    done.Height(canvas.ActualHeight());
    done.Fill(Xaml::Application::Current().Resources().Lookup(winrt::box_value(L"AccentFillColorDefaultBrush"))
                  .as<Xaml::Media::Brush>());
    Controls::Canvas::SetLeft(done, left);
    canvas.Children().Append(done);
}

// O que já veio é tudo que fica fora dos trechos pendentes (de `position` até `end` de cada parte):
// pinta esses intervalos com a cor de destaque sobre o fundo neutro da barra.
void drawDoneRanges(const Controls::Canvas& canvas, const dl::DownloadProgress& progress, double width)
{
    const double total = static_cast<double>(*progress.totalBytes);
    std::vector<std::pair<uint64_t, uint64_t>> missing;

    for (const dl::Segment& segment : progress.segments) {
        missing.emplace_back(segment.position, std::min<uint64_t>(segment.end, *progress.totalBytes));
    }

    std::sort(missing.begin(), missing.end());
    uint64_t cursor = 0;

    for (const auto& [start, end] : missing) {
        addDoneRange(canvas, width * static_cast<double>(cursor) / total, width * static_cast<double>(start) / total);
        cursor = std::max(cursor, end);
    }

    addDoneRange(canvas, width * static_cast<double>(cursor) / total, width);
}

}  // namespace

ProgressWindow::ProgressWindow(HICON icon, const dl::Settings& settings, Actions actions)
    : m_shell(shellOptions(), icon, settings), m_actions(std::move(actions))
{
    bindControls();
    enableMiddleTrim(element<Controls::TextBlock>(L"ProgressName"));
    enableMiddleTrim(element<Controls::TextBlock>(L"ProgressUrl"));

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
    element<Controls::Primitives::ButtonBase>(L"ProgressDetailsButton").Click([this](auto&&, auto&&) {
        setDetailsVisible(!m_detailsVisible);
    });

    element<Controls::Button>(L"ProgressPauseButton").Click([this](auto&&, auto&&) {
        if (dl::isActive(m_progress.status) || m_progress.status == dl::DownloadStatus::Queued) {
            m_actions.pause(m_id);
            return;
        }

        m_actions.resume(m_id);
    });

    // Cancelar para o download (ele continua na lista para retomar depois) e fecha a janela.
    element<Controls::Button>(L"ProgressCancelButton").Click([this](auto&&, auto&&) {
        m_actions.pause(m_id);
        m_shell.dismiss();
    });

    m_shell.window().Activated([this](auto&&, const Xaml::WindowActivatedEventArgs& args) {
        if (!m_focusPending || args.WindowActivationState() == Xaml::WindowActivationState::Deactivated) {
            return;
        }

        m_focusPending = false;
        focusPauseButton();
    });

    element<Controls::ToggleSwitch>(L"ProgressLimitSwitch").Toggled([this](auto&&, auto&&) { applySpeedLimit(); });
    element<Controls::NumberBox>(L"ProgressLimitBox").ValueChanged([this](auto&&, auto&&) { applySpeedLimit(); });
}

void ProgressWindow::open(const dl::DownloadEntry& entry, const dl::Settings& settings)
{
    m_id = entry.id;
    m_progress = {};
    m_loading = true;
    m_shell.applyAppearance(settings);
    setMiddleTrimmed(element<Controls::TextBlock>(L"ProgressUrl"), entry.request.url);

    const uint64_t limit = entry.request.speedLimit;
    element<Controls::ToggleSwitch>(L"ProgressLimitSwitch").IsOn(limit > 0);

    if (limit > 0) {
        element<Controls::NumberBox>(L"ProgressLimitBox").Value(static_cast<double>(limit / BYTES_PER_KILOBYTE));
    }

    element<Controls::CheckBox>(L"ProgressOpenFile").IsChecked(false);
    element<Controls::CheckBox>(L"ProgressOpenFolder").IsChecked(false);
    element<Controls::CheckBox>(L"ProgressCloseWhenDone").IsChecked(true);
    m_loading = false;

    setDetailsVisible(true);
    update(entry.progress);
    m_focusPending = true;
    m_shell.present();
}

// Ao reaparecer, o WinUI devolve o foco ao último elemento focado (o limite de velocidade, por
// exemplo): a janela reaproveitada sempre volta com o foco em Pausar.
void ProgressWindow::focusPauseButton()
{
    element<Controls::Button>(L"ProgressPauseButton").Focus(Xaml::FocusState::Programmatic);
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

// Sem as conexões a janela fica só com os números e a barra, mais baixa.
void ProgressWindow::setDetailsVisible(bool visible)
{
    m_detailsVisible = visible;
    element<Xaml::UIElement>(L"ProgressDetails").Visibility(visibleWhen(visible));
    element<Controls::Primitives::ButtonBase>(L"ProgressDetailsButton").Content(winrt::box_value(winrt::hstring(dl::tr("progress.showDetails"))));
    m_shell.fitToContent(COMPACT_HEIGHT);

    if (visible) {
        element<Controls::Primitives::ButtonBase>(L"ProgressDetailsButton").Content(winrt::box_value(winrt::hstring(dl::tr("progress.hideDetails"))));
        m_shell.fitToContent(WINDOW_HEIGHT);
    }
}

void ProgressWindow::applySpeedLimit()
{
    if (m_loading || !m_actions.setSpeedLimit) {
        return;
    }

    const auto box = element<Controls::NumberBox>(L"ProgressLimitBox");
    const bool limited = element<Controls::ToggleSwitch>(L"ProgressLimitSwitch").IsOn();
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

    setMiddleTrimmed(element<Controls::TextBlock>(L"ProgressName"), progress.fileName);
    element<Controls::FontIcon>(L"ProgressIcon").Glyph(fileTypeGlyph(progress.fileName));
    m_shell.window().Title(title);
}

void ProgressWindow::showNumbers(const dl::DownloadProgress& progress)
{
    // Duas linhas reservadas para o estado; uma mensagem de erro maior que isso aparece inteira na dica.
    const std::wstring status = statusLine(progress);
    const auto statusBlock = element<Controls::TextBlock>(L"ProgressStatus");

    if (statusBlock.Text() != status) {
        statusBlock.Text(status);
        Controls::ToolTipService::SetToolTip(statusBlock, winrt::box_value(winrt::hstring(status)));
    }

    element<Controls::TextBlock>(L"ProgressSize").Text(sizeText(progress));
    element<Controls::TextBlock>(L"ProgressReceived").Text(receivedText(progress));
    element<Controls::TextBlock>(L"ProgressSpeed").Text(dl::formatBytes(static_cast<uint64_t>(progress.bytesPerSecond)) + L"/s");
    element<Controls::TextBlock>(L"ProgressTimeLeft").Text(timeLeftText(progress));
    element<Controls::TextBlock>(L"ProgressResumable").Text(resumableText(progress.resumable));
    element<Controls::TextBlock>(L"ProgressPercent").Text(percentText(progress));

    // Sem tamanho conhecido não dá para desenhar as partes: fica a barra indeterminada.
    const bool known = progress.totalBytes.has_value();
    const auto bar = element<Controls::ProgressBar>(L"ProgressBarTotal");
    bar.Visibility(visibleWhen(!known));
    bar.IsIndeterminate(!known && dl::isActive(progress.status));
    bar.Value(percentDone(progress));
    element<Xaml::UIElement>(L"PartsTrack").Visibility(visibleWhen(known));
}

// Barra principal: o que já veio fica em destaque e cada parte pendente aparece como o trecho que
// ainda falta, então dá para ver as conexões "comendo" o arquivo de vários pontos ao mesmo tempo.
void ProgressWindow::showParts(const dl::DownloadProgress& progress)
{
    const auto canvas = element<Controls::Canvas>(L"PartsCanvas");
    const auto list = element<Controls::StackPanel>(L"PartsList");
    canvas.Children().Clear();
    list.Children().Clear();
    element<Controls::TextBlock>(L"PartsCaption").Text(dl::trf("progress.parts", progress.connections));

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
    const auto button = element<Controls::Button>(L"ProgressPauseButton");
    const bool running = dl::isActive(progress.status) || progress.status == dl::DownloadStatus::Queued;
    button.Content(winrt::box_value(winrt::hstring(dl::tr("progress.resumeButton"))));

    if (running) {
        button.Content(winrt::box_value(winrt::hstring(dl::tr("progress.pause"))));
    }

    button.IsEnabled(progress.status != dl::DownloadStatus::Completed);
    element<Controls::Button>(L"ProgressCancelButton").IsEnabled(running);
}

void ProgressWindow::finishIfCompleted(const dl::DownloadProgress& progress)
{
    if (progress.status != dl::DownloadStatus::Completed || !isOpen()) {
        return;
    }

    const auto checked = [this](std::wstring_view name) {
        const auto value = element<Controls::CheckBox>(name).IsChecked();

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

}  // namespace Downloader
