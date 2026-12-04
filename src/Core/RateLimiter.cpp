#include "RateLimiter.h"

#include <algorithm>
#include <thread>

namespace dl {

namespace {

// Folga que permite rajadas curtas sem dormir a cada bloco.
constexpr std::chrono::milliseconds SPEED_BURST{250};
constexpr std::chrono::milliseconds SLEEP_SLICE{50};

}  // namespace

void RateLimiter::setLimit(uint64_t bytesPerSecond)
{
    const std::lock_guard lock(m_mutex);
    m_speed = Bucket{static_cast<double>(bytesPerSecond), SPEED_BURST, Clock::now()};
}

void RateLimiter::setQuota(uint64_t bytes, std::chrono::hours window)
{
    const std::lock_guard lock(m_mutex);
    const double seconds = std::chrono::duration<double>(window).count();
    m_quota = Bucket{};

    if (bytes == 0 || seconds <= 0.0) {
        return;
    }

    // A cota inteira pode ser usada de uma vez; depois ela volta aos poucos ao longo da janela.
    m_quota = Bucket{static_cast<double>(bytes) / seconds, window, Clock::now() - window};
}

uint64_t RateLimiter::limit() const
{
    const std::lock_guard lock(m_mutex);

    return static_cast<uint64_t>(m_speed.bytesPerSecond);
}

bool RateLimiter::consume(uint64_t bytes, const std::atomic<bool>& cancelled)
{
    Clock::time_point wakeAt;
    {
        const std::lock_guard lock(m_mutex);
        const Clock::time_point now = Clock::now();
        wakeAt = std::max(reserve(m_speed, bytes, now), reserve(m_quota, bytes, now));
    }

    while (Clock::now() < wakeAt) {
        if (cancelled) {
            return false;
        }

        std::this_thread::sleep_for(std::min<Clock::duration>(SLEEP_SLICE, wakeAt - Clock::now()));
    }

    return !cancelled;
}

std::optional<RateLimiter::Clock::time_point> RateLimiter::quotaBlockedUntil() const
{
    const std::lock_guard lock(m_mutex);

    if (m_quota.bytesPerSecond <= 0.0) {
        return std::nullopt;
    }

    if (m_quota.nextFree <= Clock::now()) {
        return std::nullopt;
    }

    return m_quota.nextFree;
}

// Cada balde anda num relógio próprio: `nextFree` é quando a banda já reservada termina.
// Ele pode ficar até `burst` no passado: essa é a folga acumulada para rajadas (na cota, a
// janela inteira). Quem reserva espera até o novo `nextFree`.
RateLimiter::Clock::time_point RateLimiter::reserve(Bucket& bucket, uint64_t bytes, Clock::time_point now)
{
    if (bucket.bytesPerSecond <= 0.0) {
        return now;
    }

    bucket.nextFree = std::max(bucket.nextFree, now - bucket.burst);
    const std::chrono::duration<double> cost(static_cast<double>(bytes) / bucket.bytesPerSecond);
    bucket.nextFree += std::chrono::duration_cast<Clock::duration>(cost);

    return bucket.nextFree;
}

}  // namespace dl
