#ifndef DOWNLOADER_CORE_STATE_FILE_H
#define DOWNLOADER_CORE_STATE_FILE_H

#include "SegmentMap.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dl {

// Conteúdo do .dlstate: o que precisa para retomar um download segmentado.
struct ResumeState {
    std::wstring url;
    uint64_t totalSize = 0;
    std::wstring etag;
    std::wstring lastModified;
    std::vector<Segment> segments;
};

// Grava atomicamente (arquivo temporário + rename) para nunca deixar um estado pela metade.
bool saveResumeState(const std::wstring& path, const ResumeState& state);
std::optional<ResumeState> loadResumeState(const std::wstring& path);

// Leitura e escrita de arquivos "chave=valor" em UTF-8, reaproveitadas pela fila.
using KeyValueLines = std::vector<std::pair<std::wstring, std::wstring>>;
bool writeKeyValueFile(const std::wstring& path, const KeyValueLines& lines);
std::optional<KeyValueLines> readKeyValueFile(const std::wstring& path);

}  // namespace dl

#endif  // DOWNLOADER_CORE_STATE_FILE_H
