#ifndef DOWNLOADER_APP_MAIN_WINDOW_H
#define DOWNLOADER_APP_MAIN_WINDOW_H

#include <list>
#include <map>
#include <memory>

#include "BrowserOfferWindow.h"
#include "CaptureWindow.h"
#include "CompletedWindow.h"
#include "DownloadManager.h"
#include "DownloadRow.h"
#include "DuplicateWindow.h"
#include "ProgressWindow.h"
#include "SettingsWindow.h"
#include "TrayAnimator.h"
#include "TrayIcon.h"
#include "UpdateOfferWindow.h"
#include "UpdateProgressWindow.h"
#include "Updater.h"
#include "WindowPool.h"
#include "WindowShell.h"

namespace Downloader {

// Side panel filter: all, one category, unfinished or finished.
struct ListFilter
{
    enum class Kind { All, Category, Incomplete, Completed };
    Kind kind = Kind::All;
    std::wstring category;
};

// Main window. The screen comes from Ui/MainWindow.xaml; the events and state live here.
// Closing the window only hides it: the app stays in the tray until "Exit".
class MainWindow
{
public:
    explicit MainWindow(const std::shared_ptr<PerfTrace>& trace = nullptr);
    ~MainWindow();
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    void show();
    winrt::Microsoft::UI::Dispatching::DispatcherQueue dispatcher() const;

    // External request in JSON (command line, another instance, browser extension).
    void handleExternal(const std::string& message);

private:
    using Click = std::function<void()>;

    void bindElements();
    void bindCommands();
    void onClick(std::wstring_view elementName, const Click& action);
    dl::DownloadManager::Listener progressListener();
    void startManager();
    void createTrayIcon();
    void createWindowPools();
    void prewarmWindows();
    void createSettingsWindow();
    void exitApp();

    // Settings
    void openSettings();
    void applySettings(const dl::Settings& settings);
    void applyAppearance(const dl::Settings& settings);
    void applyClipboardWatch();
    void onClipboardChanged();

    // Category panel
    void rebuildCategories();
    void rebuildList();
    bool matchesFilter(const DownloadRow& row) const;
    void updateCategoryCounts();

    // Actions
    winrt::fire_and_forget addFromClipboard();
    void openCaptureWindow(const dl::NewDownload& proposal);
    void askAboutDuplicate(const dl::NewDownload& proposal);
    void resolveDuplicate(const dl::NewDownload& proposal, dl::DuplicatePolicy choice);
    void showExisting(uint64_t id);
    void showCaptureWindow(const dl::NewDownload& proposal);
    static std::wstring browserLinkOf(const dl::NewDownload& download);
    void countCancel(const dl::NewDownload& proposal);
    void offerBrowser(const std::wstring& link);
    void leaveToBrowser(const std::wstring& link);
    winrt::fire_and_forget confirmRemoveWithFiles();
    void pauseSelected();
    void resumeSelected();
    void removeSelected(bool deleteFiles);
    void removeRows(const std::vector<uint64_t>& ids, bool deleteFiles);
    void clearCompleted(); // removes finished items from the list, without deleting the files
    void openSelectedFiles();
    void openSelectedDetails(); // double click: a finished item opens the file, the others show the progress
    void openProgressWindow(uint64_t id);
    ProgressWindow* progressWindowFor(uint64_t id);
    void showSelectedInFolder();
    void copySelectedLinks();

    // Updates (MainWindowUpdates.cpp)
    void startUpdateChecks();
    winrt::fire_and_forget checkForUpdates(bool manual);
    winrt::fire_and_forget installUpdate();
    void showUpdateOffer(const UpdateOffer& offer, bool manual);
    void openUpdateOffer();
    void openUpdateProgress(const std::wstring& version);
    void showInstallFailure(const std::wstring& version);
    void showUpdateProgress(int percent);
    void updateFailed(const std::wstring& error);
    void reportUpdateStatus(const std::wstring& status, bool canCheck);

    void applyProgress(uint64_t id, const dl::DownloadProgress& progress);
    void announceTransition(const dl::DownloadProgress& previous, const dl::DownloadProgress& current);
    void showCompletedWindow(const dl::DownloadProgress& progress);
    void openCompletedWindow(const dl::DownloadProgress& progress);
    std::vector<DownloadRow*> selectedRows() const;
    void showRowMenu(const winrt::Microsoft::UI::Xaml::Input::ContextRequestedEventArgs& args);
    void updateCommands();
    void updateFooter();

    HICON m_icon = nullptr;
    dl::Settings m_settings;
    WindowShell m_shell;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ListView m_list{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ListView m_categoryList{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ContentDialog m_confirmDelete{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_confirmDeleteText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_pauseButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_resumeButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_removeButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_clearCompletedButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::MenuFlyout m_rowMenu{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem m_openFileItem{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem m_resumeItem{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::MenuFlyoutItem m_pauseItem{nullptr};
    winrt::Microsoft::UI::Xaml::FrameworkElement m_emptyState{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_footer{nullptr};

    std::unique_ptr<dl::DownloadManager> m_manager;
    std::unique_ptr<TrayIcon> m_tray;
    std::unique_ptr<TrayAnimator> m_trayAnimator; // after m_tray: destroyed before it
    // Reused windows (creating a WinUI window on demand costs ~100 ms).
    std::unique_ptr<WindowPool<CaptureWindow>> m_capturePool;
    std::unique_ptr<WindowPool<DuplicateWindow>> m_duplicatePool;
    std::unique_ptr<BrowserOfferWindow> m_browserOfferWindow; // created the first time it is needed
    std::map<std::wstring, int> m_captureCancels;             // browser link -> times its capture was cancelled
    std::unique_ptr<WindowPool<CompletedWindow>> m_completedPool;
    std::unique_ptr<WindowPool<ProgressWindow>> m_progressPool;
    std::map<uint64_t, ProgressWindow*> m_progressWindows; // the open window of each download
    std::unique_ptr<SettingsWindow> m_settingsWindow;
    std::unique_ptr<UpdateOfferWindow> m_updateOfferWindow;
    std::unique_ptr<UpdateProgressWindow> m_updateProgressWindow;
    std::map<uint64_t, std::unique_ptr<DownloadRow>> m_rows;
    std::set<uint64_t> m_removedIds;
    std::vector<ListFilter> m_filters;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_filterCounts;
    ListFilter m_filter;
    std::wstring m_lastClipboardUrl;

    Updater m_updater;
    std::optional<UpdateOffer> m_offer;
    std::wstring m_installedVersion = appVersion();
    std::wstring m_updateStatus;
    std::wstring m_announcedVersion;
    bool m_updateBusy = false;
    bool m_hostRegistered = false;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_updateTimer{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::InfoBar m_updateBar{nullptr};
    bool m_dialogOpen = false;
    bool m_exiting = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace Downloader

#endif // DOWNLOADER_APP_MAIN_WINDOW_H
