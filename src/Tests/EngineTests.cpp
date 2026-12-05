#include "Check.h"

#include "Download.h"
#include "RateLimiter.h"
#include "SegmentMap.h"
#include "StateFile.h"
#include "TestFiles.h"

#include <atomic>
#include <chrono>
#include <cstdint>

namespace {

constexpr uint64_t KILOBYTE = 1024;

}  // namespace

// Dynamic segment split, resume state and speed limit.

TEST_CASE(firstWorkerTakesWholeFile)
{
    dl::SegmentMap map;
    map.reset(1000);
    const std::optional<size_t> first = map.acquire(0, 100, true);

    CHECK(first.has_value());
    CHECK_EQ(map.position(*first), uint64_t{0});
    CHECK_EQ(map.end(*first), uint64_t{1000});
}

TEST_CASE(freeWorkerSplitsLargestSegmentInHalf)
{
    dl::SegmentMap map;
    map.reset(1000);
    const size_t first = *map.acquire(0, 100, true);
    const std::optional<size_t> second = map.acquire(1, 100, true);

    CHECK(second.has_value());
    CHECK_EQ(map.end(first), uint64_t{500});
    CHECK_EQ(map.position(*second), uint64_t{500});
    CHECK_EQ(map.end(*second), uint64_t{1000});
}

TEST_CASE(noSplitBelowMinimumSegment)
{
    dl::SegmentMap map;
    map.reset(150);
    map.acquire(0, 100, true);

    CHECK(!map.acquire(1, 100, true).has_value());
}

TEST_CASE(noSplitWhenServerRefusesRanges)
{
    dl::SegmentMap map;
    map.reset(1000);
    map.acquire(0, 100, false);

    CHECK(!map.acquire(1, 100, false).has_value());
}

TEST_CASE(advanceCompletesTheFile)
{
    dl::SegmentMap map;
    map.reset(1000);
    const size_t first = *map.acquire(0, 100, true);
    const size_t second = *map.acquire(1, 100, true);

    CHECK(!map.advance(first, 400));
    CHECK(map.advance(first, 100));
    CHECK(map.advance(second, 500));
    CHECK(map.complete());
    CHECK_EQ(map.remaining(), uint64_t{0});
}

TEST_CASE(sliceNeverPassesSegmentEnd)
{
    dl::SegmentMap map;
    map.reset(1000);
    const size_t first = *map.acquire(0, 100, true);
    map.acquire(1, 100, true);
    const dl::Slice slice = map.nextSlice(first, 4096);

    CHECK_EQ(slice.offset, uint64_t{0});
    CHECK_EQ(slice.length, uint64_t{500});
}

TEST_CASE(pendingSegmentsSurviveRestore)
{
    dl::SegmentMap map;
    map.reset(1000);
    const size_t first = *map.acquire(0, 100, true);
    map.acquire(1, 100, true);
    map.advance(first, 200);

    dl::SegmentMap restored;
    restored.restore(map.pending());

    CHECK_EQ(restored.remaining(), map.remaining());
    CHECK(!restored.complete());
}

TEST_CASE(resumeStateRoundTrip)
{
    const TempFolder folder;
    const std::wstring path = folder.file(L"x.dlstate");
    dl::ResumeState state;
    state.url = L"https://a.com/f.zip";
    state.totalSize = 1000;
    state.etag = L"\"abc\"";
    state.lastModified = L"Tue, 01 Dec 2026 10:00:00 GMT";
    state.segments = {dl::Segment{.start = 0, .position = 200, .end = 500, .owner = dl::NO_OWNER},
                      dl::Segment{.start = 500, .position = 600, .end = 1000, .owner = dl::NO_OWNER}};

    CHECK(dl::saveResumeState(path, state));
    const std::optional<dl::ResumeState> loaded = dl::loadResumeState(path);

    CHECK(loaded.has_value());

    if (!loaded) {
        return;
    }

    CHECK_EQ(loaded->url, state.url);
    CHECK_EQ(loaded->totalSize, state.totalSize);
    CHECK_EQ(loaded->etag, state.etag);
    CHECK_EQ(loaded->lastModified, state.lastModified);
    CHECK_EQ(static_cast<int>(loaded->segments.size()), 2);
    CHECK_EQ(loaded->segments.at(1).position, uint64_t{600});
}

TEST_CASE(corruptResumeStateIsRejected)
{
    const TempFolder folder;
    const std::wstring path = folder.file(L"x.dlstate");
    folder.write(L"x.dlstate", "lixo qualquer\nsem formato\n");

    CHECK(!dl::loadResumeState(path).has_value());
    CHECK(!dl::loadResumeState(folder.file(L"nao-existe.dlstate")).has_value());
}

TEST_CASE(statusKeysRoundTrip)
{
    for (const dl::DownloadStatus status : {dl::DownloadStatus::Queued, dl::DownloadStatus::Connecting,
                                            dl::DownloadStatus::Downloading, dl::DownloadStatus::Paused,
                                            dl::DownloadStatus::Completed, dl::DownloadStatus::Failed}) {
        CHECK(dl::statusFromKey(dl::statusKey(status)) == status);
    }

    CHECK(!dl::statusFromKey(L"inventado").has_value());
}

TEST_CASE(rateLimiterHoldsTheSpeed)
{
    dl::RateLimiter limiter;
    limiter.setLimit(KILOBYTE * 1024);
    const std::atomic<bool> cancelled{false};
    const auto started = std::chrono::steady_clock::now();

    for (int i = 0; i < 4; ++i) {
        limiter.consume(512 * KILOBYTE, cancelled);
    }

    const auto elapsed = std::chrono::steady_clock::now() - started;

    // 2 MB at 1 MB/s: at least ~1 s (the first second may go out at once).
    CHECK(elapsed >= std::chrono::milliseconds(900));
    CHECK(elapsed < std::chrono::seconds(4));
}

TEST_CASE(rateLimiterWithoutLimitDoesNotWait)
{
    dl::RateLimiter limiter;
    const std::atomic<bool> cancelled{false};
    const auto started = std::chrono::steady_clock::now();
    limiter.consume(100 * KILOBYTE * 1024, cancelled);

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::milliseconds(100));
}

TEST_CASE(cancelInterruptsRateLimiter)
{
    dl::RateLimiter limiter;
    limiter.setLimit(1024);
    const std::atomic<bool> cancelled{true};
    const auto started = std::chrono::steady_clock::now();
    limiter.consume(10 * KILOBYTE * 1024, cancelled);

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
}
