#include "SegmentMap.h"

#include <algorithm>
#include <iterator>

namespace dl {

namespace {

constexpr uint64_t SPLIT_FACTOR = 2;

uint64_t bytesLeft(const Segment& segment)
{
    return segment.end - segment.position;
}

bool isUnfinished(const Segment& segment)
{
    return segment.position < segment.end;
}

}  // namespace

void SegmentMap::reset(uint64_t totalSize)
{
    const std::scoped_lock lock(m_mutex);
    m_segments.assign(1, Segment{.start = 0, .position = 0, .end = totalSize, .owner = NO_OWNER});
}

void SegmentMap::restore(const std::vector<Segment>& pending)
{
    const std::scoped_lock lock(m_mutex);
    m_segments = pending;

    for (Segment& segment : m_segments) {
        segment.owner = NO_OWNER;
    }
}

std::optional<size_t> SegmentMap::acquire(int worker, uint64_t minSegment, bool allowSplit)
{
    const std::scoped_lock lock(m_mutex);
    const std::optional<size_t> idle = findIdle();

    if (idle) {
        m_segments.at(*idle).owner = worker;
        return idle;
    }

    if (!allowSplit) {
        return std::nullopt;
    }

    const std::optional<size_t> largest = findLargestOwned();

    if (!largest) {
        return std::nullopt;
    }

    Segment& victim = m_segments.at(*largest);
    const uint64_t left = bytesLeft(victim);

    if (victim.end == UNKNOWN_END || left < minSegment * SPLIT_FACTOR) {
        return std::nullopt;
    }

    const uint64_t middle = victim.position + (left / SPLIT_FACTOR);
    const uint64_t originalEnd = victim.end;
    victim.end = middle;
    m_segments.push_back(Segment{.start = middle, .position = middle, .end = originalEnd, .owner = worker});

    return m_segments.size() - 1;
}

void SegmentMap::release(size_t index)
{
    const std::scoped_lock lock(m_mutex);
    m_segments.at(index).owner = NO_OWNER;
}

void SegmentMap::rewind(size_t index)
{
    const std::scoped_lock lock(m_mutex);
    m_segments.at(index).position = m_segments.at(index).start;
}

Slice SegmentMap::nextSlice(size_t index, uint64_t available) const
{
    const std::scoped_lock lock(m_mutex);
    const Segment& segment = m_segments.at(index);

    return Slice{.offset = segment.position, .length = std::min(available, bytesLeft(segment))};
}

bool SegmentMap::advance(size_t index, uint64_t bytes)
{
    const std::scoped_lock lock(m_mutex);
    Segment& segment = m_segments.at(index);
    segment.position += bytes;

    return segment.position >= segment.end;
}

void SegmentMap::closeAt(size_t index, uint64_t end)
{
    const std::scoped_lock lock(m_mutex);
    m_segments.at(index).end = end;
}

uint64_t SegmentMap::position(size_t index) const
{
    const std::scoped_lock lock(m_mutex);
    return m_segments.at(index).position;
}

uint64_t SegmentMap::end(size_t index) const
{
    const std::scoped_lock lock(m_mutex);
    return m_segments.at(index).end;
}

uint64_t SegmentMap::remaining() const
{
    const std::scoped_lock lock(m_mutex);
    uint64_t total = 0;

    for (const Segment& segment : m_segments) {
        total += bytesLeft(segment);
    }

    return total;
}

bool SegmentMap::complete() const
{
    const std::scoped_lock lock(m_mutex);
    return std::ranges::none_of(m_segments, isUnfinished);
}

std::vector<Segment> SegmentMap::pending() const
{
    const std::scoped_lock lock(m_mutex);
    std::vector<Segment> result;
    std::ranges::copy_if(m_segments, std::back_inserter(result), isUnfinished);

    return result;
}

std::optional<size_t> SegmentMap::findIdle() const
{
    return findLargest([](const Segment& segment) { return segment.owner == NO_OWNER; });
}

std::optional<size_t> SegmentMap::findLargestOwned() const
{
    return findLargest([](const Segment& segment) { return segment.owner != NO_OWNER; });
}

template <typename Predicate>
std::optional<size_t> SegmentMap::findLargest(Predicate accepts) const
{
    std::optional<size_t> best;

    for (size_t i = 0; i < m_segments.size(); ++i) {
        const Segment& candidate = m_segments.at(i);
        const bool usable = accepts(candidate) && isUnfinished(candidate);

        if (usable && (!best || bytesLeft(candidate) > bytesLeft(m_segments.at(*best)))) {
            best = i;
        }
    }

    return best;
}

}  // namespace dl
