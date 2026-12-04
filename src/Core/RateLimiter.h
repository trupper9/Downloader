#ifndef DOWNLOADER_CORE_RATE_LIMITER_H
#define DOWNLOADER_CORE_RATE_LIMITER_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>

namespace dl {

// Controle global de banda, compartilhado por todas as conexões de todos os downloads.
// Dois "baldes" independentes:
//  - velocidade: no máximo N bytes por segundo (com folga curta para rajadas);
//  - cota: no máximo X bytes a cada H horas (libera tudo de uma vez e reabastece aos poucos).
class RateLimiter {
public:
    using Clock = std::chrono::steady_clock;

    void setLimit(uint64_t bytesPerSecond);  // 0 = sem limite
    void setQuota(uint64_t bytes, std::chrono::hours window);  // bytes 0 = sem cota
    uint64_t limit() const;

    // Retorna false se `cancelled` virou true durante a espera.
    bool consume(uint64_t bytes, const std::atomic<bool>& cancelled);

    // Quando a cota estourada volta a liberar banda; vazio se a cota não está segurando nada.
    std::optional<Clock::time_point> quotaBlockedUntil() const;

private:
    struct Bucket {
        double bytesPerSecond = 0.0;  // 0 = desligado
        Clock::duration burst{};
        Clock::time_point nextFree = Clock::now();
    };

    static Clock::time_point reserve(Bucket& bucket, uint64_t bytes, Clock::time_point now);

    mutable std::mutex m_mutex;
    Bucket m_speed;
    Bucket m_quota;
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_RATE_LIMITER_H
