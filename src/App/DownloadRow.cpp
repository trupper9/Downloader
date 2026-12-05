#include "pch.h"

#include "DownloadRow.h"

#include "DownloadManager.h"
#include "Localization.h"
#include "ProgressText.h"
#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

#include <algorithm>
#include <array>

namespace Downloader {

namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;


struct StatusGlyph {
    dl::DownloadStatus status;
    std::wstring_view glyph;
};

// Segoe Fluent icons for each status.
constexpr std::array<StatusGlyph, 6> STATUS_GLYPHS = {{
    {.status = dl::DownloadStatus::Queued, .glyph = L"\xE823"},
    {.status = dl::DownloadStatus::Connecting, .glyph = L"\xE895"},
    {.status = dl::DownloadStatus::Downloading, .glyph = L"\xE896"},
    {.status = dl::DownloadStatus::Paused, .glyph = L"\xE769"},
    {.status = dl::DownloadStatus::Completed, .glyph = L"\xE73E"},
    {.status = dl::DownloadStatus::Failed, .glyph = L"\xE783"},
}};

std::wstring_view glyphFor(dl::DownloadStatus status)
{
    const auto found = std::ranges::find_if(STATUS_GLYPHS,
                                    [status](const StatusGlyph& entry) { return entry.status == status; });

    return found->glyph;
}

}  // namespace

DownloadRow::DownloadRow(uint64_t id, const dl::DownloadRequest& request)
    : m_id(id), m_url(request.url), m_directory(request.directory), m_category(request.category)
{
    if (m_category.empty()) {
        m_category = std::wstring(dl::GENERAL_CATEGORY);
    }

    m_root = loadXaml(IDR_DOWNLOAD_ROW_XAML);
    m_root.Tag(winrt::box_value(id));
    m_icon = findElement<controls::FontIcon>(m_root, L"RowIcon");
    m_name = findElement<controls::TextBlock>(m_root, L"RowName");
    m_status = findElement<controls::TextBlock>(m_root, L"RowStatus");
    m_bar = findElement<controls::ProgressBar>(m_root, L"RowProgress");
    m_detail = findElement<controls::TextBlock>(m_root, L"RowDetail");
    enableMiddleTrim(m_name);
    enableMiddleTrim(m_detail);
    setMiddleTrimmed(m_name, dl::tr("row.unknownName"));

    if (!request.fileName.empty()) {
        setMiddleTrimmed(m_name, request.fileName);
    }
}

uint64_t DownloadRow::id() const
{
    return m_id;
}

winrt::Microsoft::UI::Xaml::FrameworkElement DownloadRow::element() const
{
    return m_root;
}

void DownloadRow::update(const dl::DownloadProgress& progress)
{
    m_progress = progress;
    const dl::DownloadStatus status = progress.status;

    if (!progress.fileName.empty()) {
        setMiddleTrimmed(m_name, progress.fileName);
    }

    m_icon.Glyph(glyphFor(status));
    m_status.Text(statusText(progress));
    setMiddleTrimmed(m_detail, detailText(progress));
    m_bar.Value(percentDone(progress));
    const bool unknownSize = status == dl::DownloadStatus::Downloading && !progress.totalBytes;
    m_bar.IsIndeterminate(status == dl::DownloadStatus::Connecting || unknownSize);
    m_bar.ShowPaused(status == dl::DownloadStatus::Paused);
    m_bar.ShowError(status == dl::DownloadStatus::Failed);
}

const dl::DownloadProgress& DownloadRow::progress() const
{
    return m_progress;
}

const std::wstring& DownloadRow::url() const
{
    return m_url;
}

const std::wstring& DownloadRow::directory() const
{
    return m_directory;
}

const std::wstring& DownloadRow::category() const
{
    return m_category;
}

bool DownloadRow::canPause() const
{
    return dl::isActive(m_progress.status) || m_progress.status == dl::DownloadStatus::Queued;
}

bool DownloadRow::canResume() const
{
    return m_progress.status == dl::DownloadStatus::Paused || m_progress.status == dl::DownloadStatus::Failed;
}

bool DownloadRow::isCompleted() const
{
    return m_progress.status == dl::DownloadStatus::Completed;
}

std::optional<uint64_t> rowIdOf(const winrt::Windows::Foundation::IInspectable& element)
{
    const auto framework = element.try_as<winrt::Microsoft::UI::Xaml::FrameworkElement>();

    if (!framework) {
        return std::nullopt;
    }

    const auto tag = framework.Tag().try_as<winrt::Windows::Foundation::IReference<uint64_t>>();

    if (!tag) {
        return std::nullopt;
    }

    return tag.Value();
}

}  // namespace Downloader
