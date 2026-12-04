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

// Faixa [start, end) do arquivo; `position` é o próximo byte a gravar.
struct Segment {
    uint64_t start = 0;
    uint64_t position = 0;
    uint64_t end = 0;
    int owner = NO_OWNER;
};

// Pedaço que o dono de um segmento pode gravar agora.
struct Slice {
    uint64_t offset = 0;
    uint64_t length = 0;
};

// Divisão dinâmica de segmentos. Uma conexão livre pega primeiro um segmento sem dono;
// se não houver, corta ao meio o segmento com mais bytes faltando e assume a metade de cima.
// Só o dono avança `position`; quem divide só encolhe o `end` do segmento alheio.
class SegmentMap {
public:
    void reset(uint64_t totalSize);  // UNKNOWN_END quando o servidor não informa o tamanho
    void restore(const std::vector<Segment>& pending);

    std::optional<size_t> acquire(int worker, uint64_t minSegment, bool allowSplit);
    void release(size_t index);
    void rewind(size_t index);  // volta ao início (servidor sem Range)

    Slice nextSlice(size_t index, uint64_t available) const;
    bool advance(size_t index, uint64_t bytes);  // true quando o segmento terminou
    void closeAt(size_t index, uint64_t end);    // fim descoberto ao chegar no EOF
    uint64_t position(size_t index) const;
    uint64_t end(size_t index) const;

    uint64_t remaining() const;
    bool complete() const;
    std::vector<Segment> pending() const;  // segmentos ainda não terminados

private:
    std::optional<size_t> findIdle() const;
    std::optional<size_t> findLargestOwned() const;
    // Segmento não terminado com mais bytes faltando entre os aceitos por `accepts`.
    template <typename Predicate>
    std::optional<size_t> findLargest(Predicate accepts) const;

    mutable std::mutex m_mutex;
    std::vector<Segment> m_segments;
};

}  // namespace dl

#endif  // DOWNLOADER_CORE_SEGMENT_MAP_H
