#include "SpeedMeter.h"

namespace dl {

namespace {

constexpr std::chrono::seconds WINDOW{3};
constexpr size_t MIN_SAMPLES = 2;

}  // namespace

void SpeedMeter::sample(uint64_t totalBytes, Clock::time_point now)
{
    m_samples.push_back(Sample{.time = now, .bytes = totalBytes});

    while (m_samples.size() > MIN_SAMPLES && now - m_samples.front().time > WINDOW) {
        m_samples.pop_front();
    }
}

double SpeedMeter::bytesPerSecond() const
{
    if (m_samples.size() < MIN_SAMPLES) {
        return 0.0;
    }

    const Sample& first = m_samples.front();
    const Sample& last = m_samples.back();
    const std::chrono::duration<double> elapsed = last.time - first.time;

    if (elapsed.count() <= 0.0 || last.bytes < first.bytes) {
        return 0.0;
    }

    return static_cast<double>(last.bytes - first.bytes) / elapsed.count();
}

void SpeedMeter::reset()
{
    m_samples.clear();
}

}  // namespace dl
