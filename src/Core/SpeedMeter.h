#ifndef DOWNLOADER_CORE_SPEED_METER_H
#define DOWNLOADER_CORE_SPEED_METER_H

#include <chrono>
#include <cstdint>
#include <deque>

namespace dl {

// Velocidade média numa janela deslizante curta: reage rápido sem ficar pulando a cada amostra.
class SpeedMeter {
public:
    using Clock = std::chrono::steady_clock;

    void sample(uint64_t totalBytes, Clock::time_point now = Clock::now());
    double bytesPerSecond() const;
    void reset();

private:
    struct Sample {
        Clock::time_point time;
        uint64_t bytes = 0;
    };

    std::deque<Sample> m_samples;
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_SPEED_METER_H
