#ifndef DOWNLOADER_APP_WINDOW_POOL_H
#define DOWNLOADER_APP_WINDOW_POOL_H

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace Downloader {

// Pool of reusable windows of one type. acquire() returns a free one (or creates one);
// when the window is closed it goes back to the pool. There is always a free one warmed up,
// so the next opening does not pay for building the window.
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

    // Leaves a free window already drawn once, ready for the next opening.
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
