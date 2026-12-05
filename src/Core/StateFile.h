#ifndef DOWNLOADER_CORE_STATE_FILE_H
#define DOWNLOADER_CORE_STATE_FILE_H

#include "SegmentMap.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dl {

// Content of the .dlstate: what is needed to resume a segmented download.
struct ResumeState {
    std::wstring url;
    uint64_t totalSize = 0;
    std::wstring etag;
    std::wstring lastModified;
    std::vector<Segment> segments;
};

// Writes atomically (temporary file + rename) so a state is never left half written.
bool saveResumeState(const std::wstring& path, const ResumeState& state);
std::optional<ResumeState> loadResumeState(const std::wstring& path);

// Reading and writing of "key=value" files in UTF-8, reused by the queue.
using KeyValueLines = std::vector<std::pair<std::wstring, std::wstring>>;
bool writeKeyValueFile(const std::wstring& path, const KeyValueLines& lines);
std::optional<KeyValueLines> readKeyValueFile(const std::wstring& path);

}  // namespace dl

#endif  // DOWNLOADER_CORE_STATE_FILE_H
