#ifndef DOWNLOADER_APP_WINDOW_POOL_H
#define DOWNLOADER_APP_WINDOW_POOL_H

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace Downloader {

// Estoque de janelas reaproveitáveis de um tipo. acquire() devolve uma livre (ou cria);
// quando a janela é fechada ela volta para o estoque. Sempre há uma livre pré-aquecida,
// então a próxima abertura não paga a montagem da janela.
template <typename Window>
class WindowPool {
public:
    using Factory = std::function<std::unique_ptr<Window>()>;

    explicit WindowPool(Factory factory)
        : m_factory(std::move(factory))
    {
    }

    Window& acquire()
    {
        if (m_idle.empty()) {
            create();
        }

        Window* window = m_idle.back();
        m_idle.pop_back();

        return *window;
    }

    // Deixa uma janela livre já desenhada uma vez, pronta para a próxima abertura.
    void prewarm()
    {
        if (!m_idle.empty()) {
            return;
        }

        create();
        m_idle.back()->prewarm();
    }

    void clear()
    {
        m_idle.clear();
        m_all.clear();
    }

private:
    void create()
    {
        m_all.push_back(m_factory());
        Window* window = m_all.back().get();
        window->onClosed([this, window] { release(window); });
        m_idle.push_back(window);
    }

    void release(Window* window)
    {
        if (std::find(m_idle.begin(), m_idle.end(), window) == m_idle.end()) {
            m_idle.push_back(window);
        }
    }

    Factory m_factory;
    std::vector<std::unique_ptr<Window>> m_all;
    std::vector<Window*> m_idle;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_WINDOW_POOL_H
