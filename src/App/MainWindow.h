#ifndef DOWNLOADER_APP_MAIN_WINDOW_H
#define DOWNLOADER_APP_MAIN_WINDOW_H

#include "CaptureWindow.h"
#include "CompletedWindow.h"
#include "DownloadManager.h"
#include "DownloadRow.h"
#include "DuplicateWindow.h"
#include "ProgressWindow.h"
#include "WindowPool.h"
#include "WindowShell.h"
#include "SettingsWindow.h"
#include "TrayAnimator.h"
#include "TrayIcon.h"
#include "UpdateOfferWindow.h"
#include "UpdateProgressWindow.h"
#include "Updater.h"

#include <list>
#include <map>
#include <memory>

namespace Downloader {

// Filtro do painel lateral: todos, uma categoria, incompletos ou completos.
struct ListFilter {
    enum class Kind { All, Category, Incomplete, Completed };
    Kind kind = Kind::All;
    std::wstring category;
};

// Janela principal. A tela vem de Ui/MainWindow.xaml; aqui ficam os eventos e o estado.
// Fechar a janela só a esconde: o app continua na bandeja até "Sair".
class MainWindow {
public:
    explicit MainWindow(std::shared_ptr<PerfTrace> trace = nullptr);
    ~MainWindow();
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    void show();
    winrt::Microsoft::UI::Dispatching::DispatcherQueue dispatcher() const;

    // Pedido externo em JSON (linha de comando, outra instância, extensão do navegador).
    void handleExternal(const std::string& message);

private:
    using Click = std::function<void()>;

    void bindElements();
    void bindCommands();
    void onClick(std::wstring_view elementName, Click action);
    void startManager();
    void createTrayIcon();
    void createWindowPools();
    void prewarmWindows();
    void createSettingsWindow();
    void exitApp();

    // Configurações
    void openSettings();
    void applySettings(const dl::Settings& settings);
    void applyAppearance(const dl::Settings& settings);
    void applyClipboardWatch();
    void onClipboardChanged();

    // Painel de categorias
    void rebuildCategories();
    void rebuildList();
    bool matchesFilter(const DownloadRow& row) const;
    void updateCategoryCounts();

    // Ações
    winrt::fire_and_forget addFromClipboard();
    void openCaptureWindow(const dl::NewDownload& proposal);
    void askAboutDuplicate(const dl::NewDownload& proposal);
    void resolveDuplicate(const dl::NewDownload& proposal, dl::DuplicatePolicy choice);
    void showExisting(uint64_t id);
    void showCaptureWindow(const dl::NewDownload& proposal);
    winrt::fire_and_forget confirmRemoveWithFiles();
    void pauseSelected();
    void resumeSelected();
    void removeSelected(bool deleteFiles);
    void removeRows(const std::vector<uint64_t>& ids, bool deleteFiles);
    void clearCompleted();  // tira os concluídos da lista, sem apagar os arquivos
    void openSelectedFiles();
    void openSelectedDetails();  // duplo clique: concluído abre o arquivo, o resto mostra o progresso
    void openProgressWindow(uint64_t id);
    ProgressWindow* progressWindowFor(uint64_t id);
    void showSelectedInFolder();
    void copySelectedLinks();

    // Atualizações (MainWindowUpdates.cpp)
    void startUpdateChecks();
    winrt::fire_and_forget checkForUpdates(bool manual);
    winrt::fire_and_forget installUpdate();
    void showUpdateOffer(const UpdateOffer& offer, bool manual);
    void openUpdateOffer();
    void updateFailed(const std::wstring& error);
    void reportUpdateStatus(const std::wstring& status, bool canCheck);

    void applyProgress(uint64_t id, const dl::DownloadProgress& progress);
    void announceTransition(const dl::DownloadProgress& previous, const dl::DownloadProgress& current);
    void showCompletedWindow(const dl::DownloadProgress& progress);
    void openCompletedWindow(const dl::DownloadProgress& progress);
    std::vector<DownloadRow*> selectedRows() const;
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
    winrt::Microsoft::UI::Xaml::FrameworkElement m_emptyState{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_footer{nullptr};

    std::unique_ptr<dl::DownloadManager> m_manager;
    std::unique_ptr<TrayIcon> m_tray;
    std::unique_ptr<TrayAnimator> m_trayAnimator;  // depois de m_tray: é destruído antes dele
    // Janelas reaproveitadas (criar uma janela WinUI na hora custa ~100 ms).
    std::unique_ptr<WindowPool<CaptureWindow>> m_capturePool;
    std::unique_ptr<WindowPool<DuplicateWindow>> m_duplicatePool;
    std::unique_ptr<WindowPool<CompletedWindow>> m_completedPool;
    std::unique_ptr<WindowPool<ProgressWindow>> m_progressPool;
    std::map<uint64_t, ProgressWindow*> m_progressWindows;  // janela aberta de cada download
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

}  // namespace Downloader

#endif  // DOWNLOADER_APP_MAIN_WINDOW_H
