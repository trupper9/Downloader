#ifndef DOWNLOADER_CORE_RATE_LIMITER_H
#define DOWNLOADER_CORE_RATE_LIMITER_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>

namespace dl {

// Global bandwidth control, shared by every connection of every download.
// Two independent "buckets":
//  - speed: at most N bytes per second (with a short slack for bursts);
//  - quota: at most X bytes every H hours (all at once, then it refills bit by bit).
class RateLimiter
{
public:
    using Clock = std::chrono::steady_clock;

    void setLimit(uint64_t bytesPerSecond);                   // 0 = no limit
    void setQuota(uint64_t bytes, std::chrono::hours window); // bytes 0 = no quota
    uint64_t limit() const;

    // Returns false if `cancelled` became true during the wait.
    bool consume(uint64_t bytes, const std::atomic<bool>& cancelled);

    // When the used-up quota frees bandwidth again; empty if the quota is not holding anything.
    std::optional<Clock::time_point> quotaBlockedUntil() const;

private:
    struct Bucket
    {
        double bytesPerSecond = 0.0; // 0 = off
        Clock::duration burst{};
        Clock::time_point nextFree = Clock::now();
    };

    static Clock::time_point reserve(Bucket& bucket, uint64_t bytes, Clock::time_point now);

    mutable std::mutex m_mutex;
    Bucket m_speed;
    Bucket m_quota;
};

} // namespace dl

#endif // DOWNLOADER_CORE_RATE_LIMITER_H
