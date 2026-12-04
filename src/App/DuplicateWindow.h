#ifndef DOWNLOADER_APP_DUPLICATE_WINDOW_H
#define DOWNLOADER_APP_DUPLICATE_WINDOW_H

#include "GlassBackdrop.h"
#include "Settings.h"

#include <functional>
#include <memory>
#include <optional>

namespace Downloader {

// "Link de download duplicado": numerar, sobrepor ou mostrar/retomar o existente.
class DuplicateWindow {
public:
    // Escolha vazia = Cancelar. `remember` = gravar a escolha como padrão nas Opções.
    using Decided = std::function<void(DuplicateWindow* window, std::optional<dl::DuplicatePolicy> choice, bool remember)>;

    DuplicateWindow(const std::wstring& url, const dl::Settings& settings, HICON icon, Decided decided);
    ~DuplicateWindow();
    DuplicateWindow(const DuplicateWindow&) = delete;
    DuplicateWindow& operator=(const DuplicateWindow&) = delete;

    void show();

private:
    void decide(std::optional<dl::DuplicatePolicy> choice);
    dl::DuplicatePolicy selected() const;

    winrt::Microsoft::UI::Xaml::Window m_window;
    winrt::Microsoft::UI::Xaml::FrameworkElement m_root{nullptr};
    std::unique_ptr<GlassBackdrop> m_glass;
    Decided m_decided;
    bool m_decidedOnce = false;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_DUPLICATE_WINDOW_H
