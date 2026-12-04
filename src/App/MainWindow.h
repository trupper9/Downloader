#ifndef DOWNLOADER_APP_MAIN_WINDOW_H
#define DOWNLOADER_APP_MAIN_WINDOW_H

#include "CaptureWindow.h"
#include "CompletedWindow.h"
#include "DownloadManager.h"
#include "DownloadRow.h"
#include "DuplicateWindow.h"
#include "GlassBackdrop.h"
#include "SettingsWindow.h"
#include "TrayAnimator.h"
#include "TrayIcon.h"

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
    MainWindow();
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
    void hideOnClose();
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
    void openSelectedFiles();
    void showSelectedInFolder();
    void copySelectedLinks();

    void applyProgress(uint64_t id, const dl::DownloadProgress& progress);
    void announceTransition(const dl::DownloadProgress& previous, const dl::DownloadProgress& current);
    void showCompletedWindow(const dl::DownloadProgress& progress);
    void openCompletedWindow(const dl::DownloadProgress& progress);
    std::vector<DownloadRow*> selectedRows() const;
    void updateCommands();
    void updateFooter();

    // Fecha janelas filhas depois do evento Closed delas (não dá para destruí-las dentro dele).
    template <typename Window>
    void forgetLater(std::list<std::unique_ptr<Window>>& windows, Window* window);

    HICON m_icon = nullptr;
    dl::Settings m_settings;
    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    std::unique_ptr<GlassBackdrop> m_glass;
    winrt::Microsoft::UI::Xaml::Controls::ListView m_list{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ListView m_categoryList{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ContentDialog m_confirmDelete{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_confirmDeleteText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_pauseButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_resumeButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::AppBarButton m_removeButton{nullptr};
    winrt::Microsoft::UI::Xaml::FrameworkElement m_emptyState{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_footer{nullptr};

    std::unique_ptr<dl::DownloadManager> m_manager;
    std::unique_ptr<TrayIcon> m_tray;
    std::unique_ptr<TrayAnimator> m_trayAnimator;  // depois de m_tray: é destruído antes dele
    std::list<std::unique_ptr<CaptureWindow>> m_captures;
    std::list<std::unique_ptr<CompletedWindow>> m_completed;
    std::list<std::unique_ptr<DuplicateWindow>> m_duplicates;
    std::unique_ptr<SettingsWindow> m_settingsWindow;
    std::map<uint64_t, std::unique_ptr<DownloadRow>> m_rows;
    std::set<uint64_t> m_removedIds;
    std::vector<ListFilter> m_filters;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_filterCounts;
    ListFilter m_filter;
    std::wstring m_lastClipboardUrl;
    bool m_dialogOpen = false;
    bool m_exiting = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_MAIN_WINDOW_H
