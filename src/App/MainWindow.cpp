#include "pch.h"

#include "MainWindow.h"

#include "ExternalRequest.h"
#include "Localization.h"
#include "PartFile.h"
#include "ProgressText.h"
#include "Shell.h"
#include "Sounds.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

#include <algorithm>
#include <chrono>
#include <format>

namespace Downloader {

namespace {

namespace Xaml = winrt::Microsoft::UI::Xaml;
namespace Controls = winrt::Microsoft::UI::Xaml::Controls;
namespace DataTransfer = winrt::Windows::ApplicationModel::DataTransfer;
using Controls::ContentDialogResult;

constexpr int WINDOW_WIDTH = 1080;
constexpr int WINDOW_HEIGHT = 680;
constexpr std::wstring_view WINDOW_TITLE = L"Downloader";
constexpr double CATEGORY_ICON_SIZE = 14.0;
constexpr double CATEGORY_SPACING = 10.0;

struct FilterLook {
    ListFilter::Kind kind;
    std::wstring_view glyph;
};

constexpr std::array<FilterLook, 4> FILTER_GLYPHS = {{
    {ListFilter::Kind::All, L"\xE8B7"},
    {ListFilter::Kind::Category, L"\xE8D5"},
    {ListFilter::Kind::Incomplete, L"\xE896"},
    {ListFilter::Kind::Completed, L"\xE73E"},
}};

std::wstring_view glyphFor(ListFilter::Kind kind)
{
    const auto found = std::find_if(FILTER_GLYPHS.begin(), FILTER_GLYPHS.end(),
                                    [kind](const FilterLook& look) { return look.kind == kind; });

    return found->glyph;
}

std::wstring filterLabel(const ListFilter& filter)
{
    switch (filter.kind) {
    case ListFilter::Kind::All:
        return dl::tr("filter.all");
    case ListFilter::Kind::Category:
        return dl::categoryLabel(filter.category);
    case ListFilter::Kind::Incomplete:
        return dl::tr("filter.incomplete");
    case ListFilter::Kind::Completed:
        return dl::tr("filter.completed");
    }

    return {};
}

// Side panel row: icon, name and counter.
Controls::Grid categoryItem(const ListFilter& filter, Controls::TextBlock& count)
{
    Controls::Grid row;
    row.ColumnSpacing(CATEGORY_SPACING);
    row.ColumnDefinitions().Append(Controls::ColumnDefinition());
    row.ColumnDefinitions().GetAt(0).Width(Xaml::GridLengthHelper::Auto());
    row.ColumnDefinitions().Append(Controls::ColumnDefinition());
    row.ColumnDefinitions().Append(Controls::ColumnDefinition());
    row.ColumnDefinitions().GetAt(2).Width(Xaml::GridLengthHelper::Auto());
    Controls::FontIcon icon;
    icon.Glyph(glyphFor(filter.kind));
    icon.FontSize(CATEGORY_ICON_SIZE);
    Controls::TextBlock name;
    name.Text(filterLabel(filter));
    name.TextWrapping(Xaml::TextWrapping::Wrap);
    Controls::Grid::SetColumn(name, 1);
    count = Controls::TextBlock();
    count.Opacity(0.6);
    Controls::Grid::SetColumn(count, 2);
    row.Children().Append(icon);
    row.Children().Append(name);
    row.Children().Append(count);

    return row;
}

winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> urlFromClipboard()
{
    const DataTransfer::DataPackageView content = DataTransfer::Clipboard::GetContent();

    if (!content.Contains(DataTransfer::StandardDataFormats::Text())) {
        co_return winrt::hstring{};
    }

    const winrt::hstring text = co_await content.GetTextAsync();

    if (!isWebUrl(std::wstring(text))) {
        co_return winrt::hstring{};
    }

    co_return text;
}

std::wstring quotaText(const std::optional<dl::RateLimiter::Clock::time_point>& blockedUntil)
{
    if (!blockedUntil) {
        return {};
    }

    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(*blockedUntil - dl::RateLimiter::Clock::now());
    const uint64_t remaining = static_cast<uint64_t>(std::max<int64_t>(seconds.count(), 0));

    return L"  ·  " + dl::trf("main.quotaReached", dl::formatDuration(remaining));
}

}  // namespace

// Closing the main window only hides it (WindowShell already does that): the app stays in the tray.
MainWindow::MainWindow(std::shared_ptr<PerfTrace> trace)
    : m_icon(loadAppIcon()),
      m_shell(WindowShellOptions{IDR_MAIN_WINDOW_XAML, std::wstring(WINDOW_TITLE), L"AppTitleBar", WINDOW_WIDTH,
                                 WINDOW_HEIGHT, false},
              m_icon, dl::defaultSettings())
{
    m_root = m_shell.root();
    perfMark(trace, L"janela montada");
    bindElements();
    bindCommands();
    startManager();
    perfMark(trace, L"lista carregada");
    createTrayIcon();
    perfMark(trace, L"bandeja");
    applySettings(m_manager->settings());
    perfMark(trace, L"categorias e opções");
    createWindowPools();
    // The other windows are built right after, one at a time and with low priority, so clicks and
    // redraws get through in between: when someone asks for a window, it already exists.
    prewarmWindows();
    startUpdateChecks();
}

MainWindow::~MainWindow()
{
    *m_alive = false;
    m_capturePool.reset();
    m_duplicatePool.reset();
    m_completedPool.reset();
    m_progressWindows.clear();
    m_progressPool.reset();
    m_settingsWindow.reset();
    m_updateOfferWindow.reset();
    m_updateProgressWindow.reset();
    m_manager.reset();
}

void MainWindow::show()
{
    const auto trace = PerfTrace::start(L"principal");
    m_shell.present(trace);
}

winrt::Microsoft::UI::Dispatching::DispatcherQueue MainWindow::dispatcher() const
{
    return m_shell.window().DispatcherQueue();
}

void MainWindow::createWindowPools()
{
    m_capturePool = std::make_unique<WindowPool<CaptureWindow>>(
        [this] { return std::make_unique<CaptureWindow>(m_icon, m_settings); });
    m_duplicatePool = std::make_unique<WindowPool<DuplicateWindow>>(
        [this] { return std::make_unique<DuplicateWindow>(m_icon, m_settings); });
    m_completedPool = std::make_unique<WindowPool<CompletedWindow>>(
        [this] { return std::make_unique<CompletedWindow>(m_icon, m_settings); });
    m_progressPool = std::make_unique<WindowPool<ProgressWindow>>([this] {
        ProgressWindow::Actions actions;
        actions.pause = [this](uint64_t id) { m_manager->pause(id); };
        actions.resume = [this](uint64_t id) { m_manager->resume(id); };
        actions.setSpeedLimit = [this](uint64_t id, uint64_t bytesPerSecond) { m_manager->setSpeedLimit(id, bytesPerSecond); };

        return std::make_unique<ProgressWindow>(m_icon, m_settings, actions);
    });
}

void MainWindow::prewarmWindows()
{
    const std::vector<std::function<void()>> steps = {
        [this] { m_capturePool->prewarm(); },
        [this] { m_duplicatePool->prewarm(); },
        [this] { m_completedPool->prewarm(); },
        [this] { m_progressPool->prewarm(); },
        [this] { createSettingsWindow(); },
    };

    const std::weak_ptr<bool> alive = m_alive;

    for (const std::function<void()>& step : steps) {
        dispatcher().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [alive, step] {
            const std::shared_ptr<bool> living = alive.lock();

            if (!living || !*living) {
                return;
            }

            step();
        });
    }
}

void MainWindow::createSettingsWindow()
{
    if (m_settingsWindow) {
        return;
    }

    SettingsWindow::Callbacks callbacks;
    callbacks.save = [this](const dl::Settings& settings) {
        const bool startupChanged = settings.startWithWindows != m_settings.startWithWindows;
        m_manager->applySettings(settings);
        applySettings(m_manager->settings());

        if (startupChanged) {
            setStartWithWindows(settings.startWithWindows);
        }
    };

    callbacks.preview = [this](const dl::Settings& settings) { applyAppearance(settings); };
    callbacks.checkUpdates = [this] { checkForUpdates(true); };
    m_settingsWindow = std::make_unique<SettingsWindow>(m_icon, m_settings, callbacks);
    reportUpdateStatus(m_updateStatus, !m_updateBusy);
    m_settingsWindow->prewarm();
}

void MainWindow::handleExternal(const std::string& message)
{
    const std::optional<ExternalRequest> request = parseExternalRequest(message);

    if (!request) {
        return;
    }

    if (request->download) {
        openCaptureWindow(*request->download);
        return;
    }

    if (request->showWindow) {
        show();
    }
}

void MainWindow::bindElements()
{
    m_list = m_shell.element<Controls::ListView>(L"DownloadList");
    m_categoryList = m_shell.element<Controls::ListView>(L"CategoryList");
    m_confirmDelete = m_shell.element<Controls::ContentDialog>(L"ConfirmDeleteDialog");
    m_confirmDeleteText = m_shell.element<Controls::TextBlock>(L"ConfirmDeleteText");
    m_pauseButton = m_shell.element<Controls::AppBarButton>(L"PauseButton");
    m_resumeButton = m_shell.element<Controls::AppBarButton>(L"ResumeButton");
    m_removeButton = m_shell.element<Controls::AppBarButton>(L"RemoveButton");
    m_clearCompletedButton = m_shell.element<Controls::AppBarButton>(L"ClearCompletedButton");
    m_emptyState = m_shell.element<Xaml::FrameworkElement>(L"EmptyState");
    m_footer = m_shell.element<Controls::TextBlock>(L"FooterText");
}

void MainWindow::bindCommands()
{
    onClick(L"AddButton", [this] { addFromClipboard(); });
    onClick(L"PauseButton", [this] { pauseSelected(); });
    onClick(L"ResumeButton", [this] { resumeSelected(); });
    onClick(L"RemoveButton", [this] { removeSelected(false); });
    onClick(L"ClearCompletedButton", [this] { clearCompleted(); });
    onClick(L"PauseAllButton", [this] { m_manager->pauseAll(); });
    onClick(L"ResumeAllButton", [this] { m_manager->resumeAll(); });
    onClick(L"SettingsButton", [this] { openSettings(); });
    onClick(L"OpenFileItem", [this] { openSelectedFiles(); });
    onClick(L"DetailsItem", [this] { openSelectedDetails(); });
    onClick(L"OpenFolderItem", [this] { showSelectedInFolder(); });
    onClick(L"CopyLinkItem", [this] { copySelectedLinks(); });
    onClick(L"ResumeItem", [this] { resumeSelected(); });
    onClick(L"PauseItem", [this] { pauseSelected(); });
    onClick(L"RemoveItem", [this] { removeSelected(false); });
    onClick(L"RemoveWithFileItem", [this] { confirmRemoveWithFiles(); });

    m_list.SelectionChanged([this](auto&&, auto&&) { updateCommands(); });
    m_list.DoubleTapped([this](auto&&, auto&&) { openSelectedDetails(); });
    m_categoryList.SelectionChanged([this](auto&&, auto&&) {
        const int32_t index = m_categoryList.SelectedIndex();

        if (index < 0 || static_cast<size_t>(index) >= m_filters.size()) {
            return;
        }

        m_filter = m_filters[static_cast<size_t>(index)];
        rebuildList();
    });
}

void MainWindow::onClick(std::wstring_view elementName, Click action)
{
    const winrt::Windows::Foundation::IInspectable element = m_root.FindName(winrt::hstring(elementName));

    if (!element) {
        return;
    }

    if (const auto button = element.try_as<Controls::Primitives::ButtonBase>()) {
        button.Click([action](auto&&, auto&&) { action(); });
        return;
    }

    if (const auto item = element.try_as<Controls::MenuFlyoutItem>()) {
        item.Click([action](auto&&, auto&&) { action(); });
    }
}

void MainWindow::startManager()
{
    // The engine reports from its own threads; everything that touches the screen goes back to the window thread.
    const auto queue = dispatcher();
    const std::weak_ptr<bool> alive = m_alive;
    m_manager = std::make_unique<dl::DownloadManager>(
        dl::defaultDataDirectory(), [this, queue, alive](uint64_t id, const dl::DownloadProgress& progress) {
            queue.TryEnqueue([this, alive, id, progress] {
                const std::shared_ptr<bool> living = alive.lock();

                if (!living || !*living) {
                    return;
                }

                applyProgress(id, progress);
            });
        });

    m_manager->load();
    m_settings = m_manager->settings();

    for (const dl::DownloadEntry& entry : m_manager->entries()) {
        applyProgress(entry.id, entry.progress);
    }
}

void MainWindow::createTrayIcon()
{
    const std::vector<TrayIcon::MenuItem> menu = {
        {dl::tr("tray.open"), [this] { show(); }},
        {dl::tr("tray.addUrl"), [this] { addFromClipboard(); }},
        {dl::tr("tray.settings"), [this] { openSettings(); }},
        {L"", nullptr},
        {dl::tr("main.resumeAll"), [this] { m_manager->resumeAll(); }},
        {dl::tr("main.pauseAll"), [this] { m_manager->pauseAll(); }},
        {L"", nullptr},
        // Exit destroys the icon itself, so it runs after the menu is done.
        {dl::tr("tray.exit"), [this] { dispatcher().TryEnqueue([this] { exitApp(); }); }},
    };

    m_tray = std::make_unique<TrayIcon>(m_icon, std::wstring(WINDOW_TITLE), [this] { show(); }, menu);
    m_trayAnimator = std::make_unique<TrayAnimator>(*m_tray);
}

void MainWindow::exitApp()
{
    m_exiting = true;
    m_capturePool.reset();
    m_duplicatePool.reset();
    m_completedPool.reset();
    m_progressWindows.clear();
    m_progressPool.reset();
    m_settingsWindow.reset();
    m_updateOfferWindow.reset();
    m_updateProgressWindow.reset();
    m_trayAnimator.reset();
    m_tray.reset();
    // Stops the downloads (saving the state of each one) before the app exits.
    m_manager.reset();
    m_shell.destroy();
    Xaml::Application::Current().Exit();
}

void MainWindow::openSettings()
{
    const auto trace = PerfTrace::start(L"opções");
    createSettingsWindow();
    m_settingsWindow->open(m_settings, trace);
}

void MainWindow::applySettings(const dl::Settings& settings)
{
    m_settings = settings;
    applyAppearance(settings);
    applyClipboardWatch();
    rebuildCategories();
    updateFooter();
}

void MainWindow::applyAppearance(const dl::Settings& settings)
{
    m_shell.applyAppearance(settings);
}

void MainWindow::applyClipboardWatch()
{
    if (!m_tray) {
        return;
    }

    m_tray->watchClipboard(nullptr);

    if (m_settings.watchClipboard) {
        m_tray->watchClipboard([this] { onClipboardChanged(); });
    }
}

// A link to a file of a captured type was copied: offer to download it (once per link).
void MainWindow::onClipboardChanged()
{
    const std::wstring text = dl::trim(clipboardText());

    if (text == m_lastClipboardUrl || !isWebUrl(text)) {
        return;
    }

    m_lastClipboardUrl = text;

    if (!dl::isCapturedType(m_settings, dl::fileNameFromUrl(text)) || dl::isIgnoredSite(m_settings, text)) {
        return;
    }

    dl::NewDownload proposal;
    proposal.url = text;
    openCaptureWindow(proposal);
}

void MainWindow::rebuildCategories()
{
    const int32_t previous = std::max(m_categoryList.SelectedIndex(), 0);
    m_filters.clear();
    m_filterCounts.clear();
    m_filters.push_back(ListFilter{ListFilter::Kind::All, L""});
    m_filters.push_back(ListFilter{ListFilter::Kind::Category, std::wstring(dl::GENERAL_CATEGORY)});

    for (const dl::Category& category : m_settings.categories) {
        m_filters.push_back(ListFilter{ListFilter::Kind::Category, category.name});
    }

    m_filters.push_back(ListFilter{ListFilter::Kind::Incomplete, L""});
    m_filters.push_back(ListFilter{ListFilter::Kind::Completed, L""});

    m_categoryList.Items().Clear();

    for (const ListFilter& filter : m_filters) {
        Controls::TextBlock count{nullptr};
        m_categoryList.Items().Append(categoryItem(filter, count));
        m_filterCounts.push_back(count);
    }

    m_categoryList.SelectedIndex(std::min<int32_t>(previous, static_cast<int32_t>(m_filters.size()) - 1));
    updateCategoryCounts();
}

bool MainWindow::matchesFilter(const DownloadRow& row) const
{
    switch (m_filter.kind) {
    case ListFilter::Kind::All:
        return true;
    case ListFilter::Kind::Category:
        return row.category() == m_filter.category;
    case ListFilter::Kind::Incomplete:
        return !row.isCompleted();
    case ListFilter::Kind::Completed:
        return row.isCompleted();
    }

    return true;
}

void MainWindow::rebuildList()
{
    m_list.Items().Clear();

    for (const auto& [id, row] : m_rows) {
        if (matchesFilter(*row)) {
            m_list.Items().Append(row->element());
        }
    }

    updateCommands();
    updateFooter();
}

void MainWindow::updateCategoryCounts()
{
    const ListFilter current = m_filter;

    for (size_t i = 0; i < m_filters.size() && i < m_filterCounts.size(); ++i) {
        m_filter = m_filters[i];
        const auto count = std::count_if(m_rows.begin(), m_rows.end(),
                                         [this](const auto& entry) { return matchesFilter(*entry.second); });
        m_filterCounts[i].Text(std::to_wstring(count));
    }

    m_filter = current;
}

winrt::fire_and_forget MainWindow::addFromClipboard()
{
    dl::NewDownload proposal;
    proposal.url = std::wstring(co_await urlFromClipboard());
    openCaptureWindow(proposal);
}

// A link already in the list: ask, or apply the choice saved in the Options.
void MainWindow::openCaptureWindow(const dl::NewDownload& proposal)
{
    if (!m_manager) {
        return;
    }

    const bool duplicate = m_manager->findByUrl(proposal.url).has_value();

    if (duplicate && m_settings.duplicates == dl::DuplicatePolicy::Ask) {
        askAboutDuplicate(proposal);
        return;
    }

    if (duplicate) {
        resolveDuplicate(proposal, m_settings.duplicates);
        return;
    }

    showCaptureWindow(proposal);
}

void MainWindow::askAboutDuplicate(const dl::NewDownload& proposal)
{
    auto decided = [this, proposal](std::optional<dl::DuplicatePolicy> choice, bool remember) {
        if (!choice || !m_manager) {
            return;
        }

        if (remember) {
            dl::Settings settings = m_manager->settings();
            settings.duplicates = *choice;
            m_manager->applySettings(settings);
            m_settings = m_manager->settings();
        }

        resolveDuplicate(proposal, *choice);
    };

    m_duplicatePool->acquire().open(proposal.url, m_settings, decided, PerfTrace::start(L"duplicado"));
}

void MainWindow::resolveDuplicate(const dl::NewDownload& proposal, dl::DuplicatePolicy choice)
{
    const std::optional<uint64_t> existing = m_manager->findByUrl(proposal.url);

    if (choice == dl::DuplicatePolicy::ShowExisting && existing) {
        showExisting(*existing);
        return;
    }

    dl::NewDownload next = proposal;
    next.overwrite = choice == dl::DuplicatePolicy::Overwrite;
    showCaptureWindow(next);
}

// "Show the finished one, or else resume it".
void MainWindow::showExisting(uint64_t id)
{
    const std::optional<dl::DownloadEntry> entry = m_manager->entry(id);

    if (!entry) {
        return;
    }

    if (entry->progress.status == dl::DownloadStatus::Completed) {
        openCompletedWindow(entry->progress);
        return;
    }

    m_manager->resume(id);
    show();
}

void MainWindow::showCaptureWindow(const dl::NewDownload& proposal)
{
    auto submit = [this](const dl::NewDownload& download) {
        if (!m_manager) {
            return;
        }

        const uint64_t id = m_manager->add(download);

        if (m_settings.showProgressWindow && download.startNow) {
            openProgressWindow(id);
        }
    };

    m_capturePool->acquire().open(proposal, m_settings, submit, PerfTrace::start(L"captura"));
}

winrt::fire_and_forget MainWindow::confirmRemoveWithFiles()
{
    const size_t count = selectedRows().size();

    if (count == 0 || m_dialogOpen) {
        co_return;
    }

    m_confirmDeleteText.Text(dl::trf("main.confirmDeleteText", count));
    m_dialogOpen = true;
    m_confirmDelete.XamlRoot(m_root.XamlRoot());
    const ContentDialogResult result = co_await m_confirmDelete.ShowAsync();
    m_dialogOpen = false;

    if (result != ContentDialogResult::Primary) {
        co_return;
    }

    removeSelected(true);
}

void MainWindow::pauseSelected()
{
    for (const DownloadRow* row : selectedRows()) {
        m_manager->pause(row->id());
    }
}

void MainWindow::resumeSelected()
{
    for (const DownloadRow* row : selectedRows()) {
        m_manager->resume(row->id());
    }
}

void MainWindow::removeSelected(bool deleteFiles)
{
    std::vector<uint64_t> ids;

    for (const DownloadRow* row : selectedRows()) {
        ids.push_back(row->id());
    }

    removeRows(ids, deleteFiles);
}

void MainWindow::clearCompleted()
{
    std::vector<uint64_t> ids;

    for (const auto& [id, row] : m_rows) {
        if (row->isCompleted()) {
            ids.push_back(id);
        }
    }

    removeRows(ids, false);
}

void MainWindow::removeRows(const std::vector<uint64_t>& ids, bool deleteFiles)
{
    for (const uint64_t id : ids) {
        m_removedIds.insert(id);
        m_manager->remove(id, deleteFiles);
        m_rows.erase(id);
    }

    rebuildList();
    updateCategoryCounts();
    updateCommands();
    updateFooter();
}

void MainWindow::openSelectedFiles()
{
    for (const DownloadRow* row : selectedRows()) {
        if (row->isCompleted()) {
            openWithShell(row->progress().filePath);
        }
    }
}

void MainWindow::openSelectedDetails()
{
    for (const DownloadRow* row : selectedRows()) {
        if (row->isCompleted()) {
            openWithShell(row->progress().filePath);
            continue;
        }

        openProgressWindow(row->id());
    }
}

void MainWindow::openProgressWindow(uint64_t id)
{
    if (!m_manager || !m_progressPool) {
        return;
    }

    ProgressWindow* open = progressWindowFor(id);

    if (open) {
        open->focus();
        return;
    }

    const std::optional<dl::DownloadEntry> entry = m_manager->entry(id);

    if (!entry) {
        return;
    }

    ProgressWindow& window = m_progressPool->acquire();
    window.open(*entry, m_settings);
    m_progressWindows[id] = &window;
}

// The window goes back to the pool when closed and may show another download later.
ProgressWindow* MainWindow::progressWindowFor(uint64_t id)
{
    const auto found = m_progressWindows.find(id);

    if (found == m_progressWindows.end()) {
        return nullptr;
    }

    if (!found->second->isOpen() || found->second->downloadId() != id) {
        m_progressWindows.erase(found);
        return nullptr;
    }

    return found->second;
}

void MainWindow::showSelectedInFolder()
{
    const std::vector<DownloadRow*> rows = selectedRows();

    if (rows.empty()) {
        return;
    }

    const DownloadRow* row = rows.front();

    if (row->isCompleted() && dl::fileExists(row->progress().filePath)) {
        showInExplorer(row->progress().filePath);
        return;
    }

    openWithShell(row->directory());
}

void MainWindow::copySelectedLinks()
{
    std::wstring links;

    for (const DownloadRow* row : selectedRows()) {
        links += row->url() + L"\r\n";
    }

    if (links.empty()) {
        return;
    }

    // So the clipboard monitor does not offer one of our own links again.
    m_lastClipboardUrl = dl::trim(links);
    DataTransfer::DataPackage package;
    package.SetText(dl::trim(links));
    DataTransfer::Clipboard::SetContent(package);
}

void MainWindow::applyProgress(uint64_t id, const dl::DownloadProgress& progress)
{
    if (m_removedIds.contains(id) || !m_manager) {
        return;
    }

    auto found = m_rows.find(id);

    if (found == m_rows.end()) {
        const std::optional<dl::DownloadEntry> entry = m_manager->entry(id);

        if (!entry) {
            return;
        }

        found = m_rows.emplace(id, std::make_unique<DownloadRow>(id, entry->request)).first;
        found->second->update(progress);

        if (matchesFilter(*found->second)) {
            m_list.Items().Append(found->second->element());
        }

        updateCategoryCounts();
        updateCommands();
        updateFooter();

        return;
    }

    DownloadRow& row = *found->second;
    const dl::DownloadProgress previous = row.progress();
    ProgressWindow* progressWindow = progressWindowFor(id);

    if (progressWindow) {
        progressWindow->update(progress);
    }

    const bool matchedBefore = matchesFilter(row);
    row.update(progress);

    if (previous.status != progress.status) {
        announceTransition(previous, progress);
        updateCategoryCounts();
    }

    if (matchedBefore != matchesFilter(row)) {
        rebuildList();
    }

    updateCommands();
    updateFooter();
}

void MainWindow::announceTransition(const dl::DownloadProgress& previous, const dl::DownloadProgress& current)
{
    if (!dl::isActive(previous.status) || !m_trayAnimator) {
        return;
    }

    if (current.status == dl::DownloadStatus::Completed) {
        m_trayAnimator->flash(TrayFlash::Completed);
        playSound(m_settings, SoundEvent::Completed);
        showCompletedWindow(current);

        return;
    }

    if (current.status == dl::DownloadStatus::Failed) {
        m_trayAnimator->flash(TrayFlash::Failed);
        playSound(m_settings, SoundEvent::Failed);
        m_tray->notify(dl::tr("notify.failed"), current.fileName + L"\n" + current.error);

        return;
    }

    if (current.status == dl::DownloadStatus::Paused) {
        m_trayAnimator->flash(TrayFlash::Paused);
    }
}

void MainWindow::showCompletedWindow(const dl::DownloadProgress& progress)
{
    if (!m_settings.showCompletedWindow) {
        m_tray->notify(dl::tr("notify.completed"), progress.fileName);
        return;
    }

    openCompletedWindow(progress);
}

void MainWindow::openCompletedWindow(const dl::DownloadProgress& progress)
{
    auto closed = [this](bool dontShowAgain) {
        if (dontShowAgain && m_manager) {
            dl::Settings settings = m_manager->settings();
            settings.showCompletedWindow = false;
            m_manager->applySettings(settings);
            m_settings = m_manager->settings();
        }
    };

    m_completedPool->acquire().open(progress, m_settings, closed, PerfTrace::start(L"concluído"));
}

std::vector<DownloadRow*> MainWindow::selectedRows() const
{
    std::vector<DownloadRow*> rows;

    for (const winrt::Windows::Foundation::IInspectable& selected : m_list.SelectedItems()) {
        const std::optional<uint64_t> id = rowIdOf(selected);

        if (!id || !m_rows.contains(*id)) {
            continue;
        }

        rows.push_back(m_rows.at(*id).get());
    }

    return rows;
}

void MainWindow::updateCommands()
{
    const std::vector<DownloadRow*> rows = selectedRows();
    m_pauseButton.IsEnabled(std::any_of(rows.begin(), rows.end(), [](const DownloadRow* row) { return row->canPause(); }));
    m_resumeButton.IsEnabled(std::any_of(rows.begin(), rows.end(), [](const DownloadRow* row) { return row->canResume(); }));
    m_removeButton.IsEnabled(!rows.empty());
    m_clearCompletedButton.IsEnabled(std::any_of(m_rows.begin(), m_rows.end(), [](const auto& entry) { return entry.second->isCompleted(); }));
}

void MainWindow::updateFooter()
{
    int active = 0;
    double speed = 0.0;

    for (const auto& [id, row] : m_rows) {
        if (dl::isActive(row->progress().status)) {
            ++active;
            speed += row->progress().bytesPerSecond;
        }
    }

    m_emptyState.Visibility(Xaml::Visibility::Collapsed);

    if (m_list.Items().Size() == 0) {
        m_emptyState.Visibility(Xaml::Visibility::Visible);
    }

    std::wstring quota;

    if (m_manager) {
        quota = quotaText(m_manager->quotaBlockedUntil());
    }

    const std::wstring speedText = dl::formatBytes(static_cast<uint64_t>(speed)) + L"/s";
    m_footer.Text(dl::trf("main.footer", active, speedText, speedLimitText(m_settings.speedLimitBytes), m_rows.size()) +
                  quota);

    if (!m_trayAnimator) {
        return;
    }

    m_trayAnimator->setDownloading(active > 0);
    m_tray->setTooltip(std::wstring(WINDOW_TITLE));

    if (active > 0) {
        m_tray->setTooltip(dl::trf("main.trayTooltip", WINDOW_TITLE, active, speedText));
    }
}

}  // namespace Downloader
