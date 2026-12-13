#include "pch.h"

#include "CaptureWindow.h"

#include <filesystem>

#include "Dialogs.h"
#include "ExternalRequest.h"
#include "ExternalTool.h"
#include "Localization.h"
#include "PartFile.h"
#include "Remote.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "resource.h"

namespace Downloader {

namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 660;
constexpr int WINDOW_HEIGHT = 300;
constexpr std::wstring_view SEPARATOR = L"  ·  ";
constexpr size_t MAX_VIDEO_TITLE = 150;

WindowShellOptions shellOptions()
{
    return {.xamlResource = IDR_CAPTURE_WINDOW_XAML,
            .title = dl::tr("capture.title"),
            .titleBarElement = L"CaptureTitleBar",
            .width = WINDOW_WIDTH,
            .height = WINDOW_HEIGHT,
            .dialog = true,
            .fitHeight = true};
}

std::wstring initialFileName(const dl::NewDownload& proposal)
{
    if (!proposal.fileName.empty()) {
        return dl::sanitizeFileName(proposal.fileName);
    }

    return dl::sanitizeFileName(dl::fileNameFromUrl(proposal.url));
}

std::wstring sizeDescription(const dl::RemoteFile& file)
{
    std::wstring text = dl::tr("capture.sizeUnknown");

    if (file.totalSize) {
        text = dl::trf("capture.size", dl::formatBytes(*file.totalSize));
    }

    if (!file.rangeable) {
        text += std::wstring(SEPARATOR) + dl::tr("capture.noRanges");
    }

    return text;
}

std::wstring categoryFromName(const dl::Settings& settings, const std::wstring& fileName)
{
    const std::optional<dl::Category> category = dl::categoryFor(settings, fileName);

    if (!category) {
        return std::wstring(dl::GENERAL_CATEGORY);
    }

    return category->name;
}

// The item shows the translated name and keeps the internal name in Tag.
void appendCategory(const controls::ComboBox& box, const std::wstring& name)
{
    const controls::ComboBoxItem item;
    item.Content(winrt::box_value(winrt::hstring(dl::categoryLabel(name))));
    item.Tag(winrt::box_value(winrt::hstring(name)));
    box.Items().Append(item);
}

void appendQuality(const controls::ComboBox& box, const dl::MediaChoice& choice)
{
    const controls::ComboBoxItem item;
    item.Content(winrt::box_value(winrt::hstring(choice.label)));
    item.Tag(winrt::box_value(winrt::hstring(choice.value)));
    box.Items().Append(item);
}

std::wstring mediaDescription(const dl::MediaDetails& details, bool needsFfmpeg)
{
    if (details.drm) {
        return dl::tr("error.mediaDrm");
    }

    if (details.live) {
        return dl::tr("error.mediaLive");
    }

    if (!details.error.empty()) {
        return dl::trf("capture.mediaFailed", details.error);
    }

    std::wstring text = dl::tr("capture.video");

    if (details.seconds) {
        text += std::wstring(SEPARATOR) + dl::formatDuration(*details.seconds);
    }

    if (needsFfmpeg) {
        text += std::wstring(SEPARATOR) + dl::trf("capture.noFfmpeg", dl::installCommand(dl::Tool::Ffmpeg));
    }

    return text;
}

std::wstring categoryNameOf(const winrt::Windows::Foundation::IInspectable& item)
{
    return std::wstring(winrt::unbox_value<winrt::hstring>(item.as<controls::ComboBoxItem>().Tag()));
}

} // namespace

CaptureWindow::CaptureWindow(HICON icon, const dl::Settings& settings)
    : m_shell(shellOptions(), icon, settings), m_settings(settings)
{
    bindElements();
}

void CaptureWindow::onCancelled(Cancelled cancelled)
{
    m_cancelled = std::move(cancelled);
}

void CaptureWindow::open(const dl::NewDownload& proposal, const dl::Settings& settings, Submit submit,
                         const std::shared_ptr<PerfTrace>& trace)
{
    ++m_generation;
    m_proposal = proposal;
    m_settings = settings;
    m_submit = std::move(submit);
    m_pathEdited = false;
    m_categoryPicked = !proposal.category.empty();
    m_shell.applyAppearance(settings);
    fillCategories();

    const std::wstring fileName = initialFileName(m_proposal);
    std::wstring category = m_proposal.category;

    if (category.empty()) {
        category = categoryFromName(m_settings, fileName);
    }

    setMiddleTrimmed(m_url, m_proposal.url);
    applyCategory(category);
    setPath(dl::joinPath(dl::directoryFor(m_settings, category), fileName));

    if (!m_proposal.directory.empty()) {
        setPath(dl::joinPath(m_proposal.directory, fileName));
    }

    m_busy.IsActive(true);
    m_busy.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
    showInfo(dl::tr("capture.querying"));
    resetQualities();
    perfMark(trace, L"data filled in");
    m_focusStart = true;
    m_shell.present(trace);

    if (m_proposal.media != dl::MediaKind::File) {
        probeMedia(m_generation);
        return;
    }

    probeServer(m_generation);
}

void CaptureWindow::prewarm()
{
    m_shell.prewarm();
}

void CaptureWindow::onClosed(std::function<void()> callback)
{
    m_shell.onDismissed([this, callback = std::move(callback)] {
        // Still set here only when the window closed without starting the download.
        if (m_cancelled) {
            m_inspectCancel->store(true);
            const Cancelled cancelled = std::move(m_cancelled);
            m_cancelled = nullptr;
            cancelled();
        }

        if (callback) {
            callback();
        }
    });
}

void CaptureWindow::bindElements()
{
    m_url = m_shell.element<controls::TextBlock>(L"CaptureUrl");
    m_name = m_shell.element<controls::TextBlock>(L"CaptureName");
    m_icon = m_shell.element<controls::FontIcon>(L"CaptureIcon");
    m_category = m_shell.element<controls::ComboBox>(L"CaptureCategory");
    m_quality = m_shell.element<controls::ComboBox>(L"CaptureQuality");
    m_path = m_shell.element<controls::TextBlock>(L"CapturePath");
    m_info = m_shell.element<controls::TextBlock>(L"CaptureInfo");
    m_busy = m_shell.element<controls::ProgressRing>(L"CaptureBusy");
    m_start = m_shell.element<controls::Button>(L"CaptureStart");
    enableMiddleTrim(m_name);
    enableMiddleTrim(m_url);
    enableMiddleTrim(m_path);

    m_start.Click([this](auto&&, auto&&) { submit(true); });
    m_shell.element<controls::Button>(L"CaptureLater").Click([this](auto&&, auto&&) { submit(false); });
    m_shell.element<controls::Button>(L"CaptureCancel").Click([this](auto&&, auto&&) { close(); });
    // The window is reused and, when it shows again, WinUI gives focus back to the last button used:
    // without this, after "Download later" the Enter of the next capture would postpone instead of start.
    m_shell.window().Activated([this](auto&&, const winrt::Microsoft::UI::Xaml::WindowActivatedEventArgs& args) {
        if (!m_focusStart ||
            args.WindowActivationState() == winrt::Microsoft::UI::Xaml::WindowActivationState::Deactivated) {
            return;
        }

        m_focusStart = false;
        focusStart();
    });

    m_shell.element<controls::Button>(L"CaptureBrowse").Click([this](auto&&, auto&&) { browse(); });
    // Changing the category moves the file to its folder.
    m_category.SelectionChanged([this](auto&&, auto&&) {
        if (m_updating) {
            return;
        }

        m_categoryPicked = true;
        setPath(dl::joinPath(dl::directoryFor(m_settings, selectedCategory()), currentFileName()));
    });
}

void CaptureWindow::fillCategories()
{
    m_updating = true;
    m_category.Items().Clear();
    appendCategory(m_category, std::wstring(dl::GENERAL_CATEGORY));

    for (const dl::Category& category : m_settings.categories) {
        appendCategory(m_category, category.name);
    }

    m_updating = false;
}

// The server query runs off the window thread and comes back to it only to show the result.
winrt::fire_and_forget CaptureWindow::probeServer(uint64_t generation)
{
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = m_shell.window().DispatcherQueue();
    const std::wstring url = m_proposal.url;
    const std::vector<std::wstring> headers = m_proposal.headers;

    co_await winrt::resume_background();
    const dl::HttpSession session{std::wstring(dl::DEFAULT_USER_AGENT)};
    const dl::ProbeResult result = dl::probeRemote(session, url, headers);

    co_await wil::resume_foreground(queue);
    const std::shared_ptr<bool> living = alive.lock();

    if (!living || !*living || generation != m_generation) {
        co_return;
    }

    showRemoteInfo(result);
}

void CaptureWindow::showRemoteInfo(const dl::ProbeResult& result)
{
    m_busy.IsActive(false);
    m_busy.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);

    if (!result.file) {
        showInfo(dl::trf("capture.probeFailed", result.error));
        return;
    }

    showInfo(sizeDescription(*result.file));

    // The name the server suggests wins over the one taken from the URL, unless you already changed it.
    if (m_pathEdited || !m_proposal.fileName.empty()) {
        return;
    }

    applyFileName(result.file->suggestedName);
}

// Videos show the quality list from the start, with only "Best" until the stream is read.
void CaptureWindow::resetQualities()
{
    m_inspectCancel->store(true);
    m_inspectCancel = std::make_shared<std::atomic<bool>>(false);
    m_quality.Items().Clear();
    m_quality.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);

    if (m_proposal.media == dl::MediaKind::File) {
        return;
    }

    appendQuality(m_quality, dl::MediaChoice{.label = dl::tr("media.best"), .value = L""});
    m_quality.SelectedIndex(0);
    m_quality.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
}

std::wstring CaptureWindow::selectedQuality() const
{
    const auto selected = m_quality.SelectedItem();

    if (!selected || m_proposal.media == dl::MediaKind::File) {
        return L"";
    }

    return std::wstring(winrt::unbox_value<winrt::hstring>(selected.as<controls::ComboBoxItem>().Tag()));
}

// Reading a stream list is quick; asking yt-dlp about a page can take a few seconds.
winrt::fire_and_forget CaptureWindow::probeMedia(uint64_t generation)
{
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = m_shell.window().DispatcherQueue();
    const std::shared_ptr<std::atomic<bool>> cancel = m_inspectCancel;
    const dl::MediaQuery query{.kind = m_proposal.media,
                               .url = m_proposal.url,
                               .headers = m_proposal.headers,
                               .ytDlpPath = m_settings.ytDlpPath};

    co_await winrt::resume_background();
    const dl::HttpSession session{std::wstring(dl::DEFAULT_USER_AGENT)};
    const dl::MediaDetails details = dl::inspectMedia(session, query, *cancel);

    co_await wil::resume_foreground(queue);
    const std::shared_ptr<bool> living = alive.lock();

    if (!living || !*living || generation != m_generation) {
        co_return;
    }

    showMediaInfo(details);
}

void CaptureWindow::showMediaInfo(const dl::MediaDetails& details)
{
    m_busy.IsActive(false);
    m_busy.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
    // FFmpeg joins the separate video and audio that DASH and most sites send.
    const bool needsFfmpeg =
        m_proposal.media != dl::MediaKind::Hls && dl::findTool(dl::Tool::Ffmpeg, m_settings.ffmpegPath).empty();
    showInfo(mediaDescription(details, needsFfmpeg));

    if (!details.qualities.empty()) {
        m_quality.Items().Clear();

        for (const dl::MediaChoice& choice : details.qualities) {
            appendQuality(m_quality, choice);
        }

        m_quality.SelectedIndex(0);
    }

    // The page title from the extension may be generic ("YouTube"); the video title is better.
    if (details.title.empty() || m_pathEdited) {
        return;
    }

    std::wstring name = dl::trim(dl::sanitizeFileName(details.title));

    if (name.size() > MAX_VIDEO_TITLE) {
        name.resize(MAX_VIDEO_TITLE);
    }

    if (name.empty()) {
        return;
    }

    applyFileName(name + std::filesystem::path(currentFileName()).extension().wstring());
}

void CaptureWindow::applyFileName(const std::wstring& fileName)
{
    std::wstring category = selectedCategory();

    if (!m_categoryPicked) {
        category = categoryFromName(m_settings, fileName);
        applyCategory(category);
    }

    setPath(dl::joinPath(dl::directoryFor(m_settings, category), fileName));
}

void CaptureWindow::applyCategory(const std::wstring& category)
{
    m_updating = true;
    m_category.SelectedIndex(0);

    for (uint32_t i = 0; i < m_category.Items().Size(); ++i) {
        if (categoryNameOf(m_category.Items().GetAt(i)) == category) {
            m_category.SelectedIndex(static_cast<int32_t>(i));
        }
    }

    m_updating = false;
}

std::wstring CaptureWindow::selectedCategory() const
{
    const auto selected = m_category.SelectedItem();

    if (!selected) {
        return std::wstring(dl::GENERAL_CATEGORY);
    }

    return categoryNameOf(selected);
}

std::wstring CaptureWindow::currentFileName() const
{
    return std::filesystem::path(m_pathValue).filename().wstring();
}

// The header follows the destination: file name and type icon.
void CaptureWindow::setPath(const std::wstring& path)
{
    m_updating = true;
    m_pathValue = path;
    setMiddleTrimmed(m_path, path);
    m_updating = false;

    const std::wstring fileName = std::filesystem::path(path).filename().wstring();
    setMiddleTrimmed(m_name, fileName);
    m_icon.Glyph(fileTypeGlyph(fileName));
}

void CaptureWindow::submit(bool startNow)
{
    // The link is read-only: what came from the browser counts, with its cookies and headers.
    const std::filesystem::path path(dl::trim(m_pathValue));

    if (!isWebUrl(m_proposal.url) || path.filename().empty()) {
        showInfo(dl::tr("capture.invalid"));
        return;
    }

    dl::NewDownload download = m_proposal;
    download.category = selectedCategory();
    download.directory = path.parent_path().wstring();
    download.fileName = path.filename().wstring();
    download.quality = selectedQuality();
    download.startNow = startNow;
    m_cancelled = nullptr;
    m_submit(download);
    close();
}

// Up to two lines reserved; a longer message shows in full in the tooltip.
void CaptureWindow::showInfo(const std::wstring& text)
{
    m_info.Text(text);
    controls::ToolTipService::SetToolTip(m_info, winrt::box_value(winrt::hstring(text)));
}

void CaptureWindow::focusStart()
{
    m_start.Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic);
}

// Gives focus back to "Start download" before hiding: that is what WinUI restores next time.
void CaptureWindow::close()
{
    focusStart();
    m_shell.dismiss();
}

void CaptureWindow::browse()
{
    const std::optional<std::wstring> chosen = pickSaveFile(windowHandle(m_shell.window()), m_pathValue);

    if (!chosen) {
        return;
    }

    m_pathEdited = true;
    setPath(*chosen);
}

} // namespace Downloader
