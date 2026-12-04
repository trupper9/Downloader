#ifndef DOWNLOADER_APP_DUPLICATE_WINDOW_H
#define DOWNLOADER_APP_DUPLICATE_WINDOW_H

#include "Settings.h"
#include "WindowShell.h"

#include <functional>
#include <memory>
#include <optional>

namespace Downloader {

// "Link de download duplicado": numerar, sobrepor ou mostrar/retomar o existente.
// Reaproveitada: open() mostra para um novo link.
class DuplicateWindow {
public:
    // Escolha vazia = Cancelar. `remember` = gravar a escolha como padrão nas Opções.
    using Decided = std::function<void(std::optional<dl::DuplicatePolicy> choice, bool remember)>;

    DuplicateWindow(HICON icon, const dl::Settings& settings);

    void open(const std::wstring& url, const dl::Settings& settings, Decided decided,
              const std::shared_ptr<PerfTrace>& trace = nullptr);
    void prewarm();
    void onClosed(std::function<void()> callback);

private:
    void decide(std::optional<dl::DuplicatePolicy> choice);
    dl::DuplicatePolicy selected() const;

    WindowShell m_shell;
    Decided m_decided;
    std::function<void()> m_onClosed;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_DUPLICATE_WINDOW_H
