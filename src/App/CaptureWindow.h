#ifndef DOWNLOADER_APP_CAPTURE_WINDOW_H
#define DOWNLOADER_APP_CAPTURE_WINDOW_H

#include "DownloadManager.h"
#include "WindowShell.h"

#include <functional>
#include <memory>

namespace Downloader {

// Janelinha que aparece quando um download é capturado: URL, categoria, onde salvar e tamanho; iniciar agora ou depois.
// É criada uma vez e reaproveitada: open() preenche os dados de um novo pedido.
class CaptureWindow {
public:
    using Submit = std::function<void(const dl::NewDownload& download)>;

    CaptureWindow(HICON icon, const dl::Settings& settings);

    void open(const dl::NewDownload& proposal, const dl::Settings& settings, Submit submit,
              const std::shared_ptr<PerfTrace>& trace = nullptr);
    void prewarm();
    void onClosed(std::function<void()> callback);

private:
    void bindElements();
    void fillCategories();
    winrt::fire_and_forget probeServer(uint64_t generation);
    void showRemoteInfo(const dl::ProbeResult& result);
    void applyFileName(const std::wstring& fileName);
    void applyCategory(const std::wstring& category);
    std::wstring selectedCategory() const;
    std::wstring currentFileName() const;
    void setPath(const std::wstring& path);
    void submit(bool startNow);
    void browse();
    void focusStart();
    void showInfo(const std::wstring& text);
    void close();

    WindowShell m_shell;
    dl::NewDownload m_proposal;
    dl::Settings m_settings;
    Submit m_submit;
    uint64_t m_generation = 0;  // ignora respostas de servidor de uma abertura anterior
    bool m_pathEdited = false;
    bool m_categoryPicked = false;
    bool m_updating = false;
    bool m_focusStart = false;  // ao ativar, o foco volta para "Iniciar download"
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_url{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_name{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_icon{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_category{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_path{nullptr};
    std::wstring m_pathValue;  // caminho inteiro (o campo pode mostrar cortado no meio)
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_info{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressRing m_busy{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button m_start{nullptr};
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_CAPTURE_WINDOW_H
