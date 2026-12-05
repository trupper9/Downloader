#include "RateLimiter.h"

#include <algorithm>
#include <thread>

namespace dl {

namespace {

// Slack that allows short bursts without sleeping on every block.
constexpr std::chrono::milliseconds SPEED_BURST{250};
constexpr std::chrono::milliseconds SLEEP_SLICE{50};

}  // namespace

void RateLimiter::setLimit(uint64_t bytesPerSecond)
{
    const std::scoped_lock lock(m_mutex);
    m_speed =
        Bucket{.bytesPerSecond = static_cast<double>(bytesPerSecond), .burst = SPEED_BURST, .nextFree = Clock::now()};
}

void RateLimiter::setQuota(uint64_t bytes, std::chrono::hours window)
{
    const std::scoped_lock lock(m_mutex);
    const double seconds = std::chrono::duration<double>(window).count();
    m_quota = Bucket{};

    if (bytes == 0 || seconds <= 0.0) {
        return;
    }

    // The whole quota can be used at once; then it comes back bit by bit over the window.
    m_quota = Bucket{
        .bytesPerSecond = static_cast<double>(bytes) / seconds, .burst = window, .nextFree = Clock::now() - window};
}

uint64_t RateLimiter::limit() const
{
    const std::scoped_lock lock(m_mutex);
    return static_cast<uint64_t>(m_speed.bytesPerSecond);
}

bool RateLimiter::consume(uint64_t bytes, const std::atomic<bool>& cancelled)
{
    Clock::time_point wakeAt;
    {
        const std::scoped_lock lock(m_mutex);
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
    const std::scoped_lock lock(m_mutex);

    if (m_quota.bytesPerSecond <= 0.0) {
        return std::nullopt;
    }

    if (m_quota.nextFree <= Clock::now()) {
        return std::nullopt;
    }

    return m_quota.nextFree;
}

// Each bucket runs on its own clock: `nextFree` is when the bandwidth already reserved ends.
// It can be up to `burst` in the past: that is the saved slack for bursts (for the quota, the
// whole window). Whoever reserves waits until the new `nextFree`.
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
