#ifndef DOWNLOADER_CORE_SEGMENT_MAP_H
#define DOWNLOADER_CORE_SEGMENT_MAP_H

#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <vector>

namespace dl {

constexpr uint64_t UNKNOWN_END = std::numeric_limits<uint64_t>::max();
constexpr int NO_OWNER = -1;

// Range [start, end) of the file; `position` is the next byte to write.
struct Segment {
    uint64_t start = 0;
    uint64_t position = 0;
    uint64_t end = 0;
    int owner = NO_OWNER;
};

// The piece the owner of a segment may write now.
struct Slice {
    uint64_t offset = 0;
    uint64_t length = 0;
};

// Dynamic segment split. A free connection first takes a segment with no owner;
// if there is none, it cuts the segment with the most bytes left in half and takes the upper half.
// Only the owner moves `position`; whoever splits only shrinks the `end` of the other segment.
class SegmentMap {
public:
    void reset(uint64_t totalSize);  // UNKNOWN_END when the server does not give the size
    void restore(const std::vector<Segment>& pending);

    std::optional<size_t> acquire(int worker, uint64_t minSegment, bool allowSplit);
    void release(size_t index);
    void rewind(size_t index);  // back to the start (server without Range)

    Slice nextSlice(size_t index, uint64_t available) const;
    bool advance(size_t index, uint64_t bytes);  // true when the segment is done
    void closeAt(size_t index, uint64_t end);    // end found when reaching EOF
    uint64_t position(size_t index) const;
    uint64_t end(size_t index) const;

    uint64_t remaining() const;
    bool complete() const;
    std::vector<Segment> pending() const;  // segments not finished yet

private:
    std::optional<size_t> findIdle() const;
    std::optional<size_t> findLargestOwned() const;
    // Unfinished segment with the most bytes left among the ones `accepts` takes.
    template <typename Predicate>
    std::optional<size_t> findLargest(Predicate accepts) const;

    mutable std::mutex m_mutex;
    std::vector<Segment> m_segments;
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_SEGMENT_MAP_H
