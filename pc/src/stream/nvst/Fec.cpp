#include "stream/nvst/Fec.h"

#include <array>

namespace kumori::fec {

struct Field {
    std::array<std::uint8_t, 512> exp{};
    std::array<std::uint8_t, 256> log{};
    constexpr Field()
    {
        unsigned x = 1;
        for (int i = 0; i < 255; ++i) {
            exp[i] = exp[i + 255] = std::uint8_t(x);
            log[x] = std::uint8_t(i);
            x <<= 1;
            if (x & 0x100) x ^= 0x11d;
        }
    }
    constexpr std::uint8_t mul(std::uint8_t a, std::uint8_t b) const { return a && b ? exp[log[a] + log[b]] : 0; }
    constexpr std::uint8_t inv(std::uint8_t a) const { return exp[255 - log[a]]; }
};
static constexpr Field F;

static std::uint8_t weight(int row, int column, int repairs) { return F.inv(std::uint8_t((repairs + column) ^ row)); }

// to += from * k
static void add(std::uint8_t* to, View from, std::uint8_t k)
{
    if (!k) return;
    std::array<std::uint8_t, 256> table;
    for (int i = 0; i < 256; ++i) table[i] = F.mul(std::uint8_t(i), k);
    for (std::size_t i = 0; i < from.size(); ++i) to[i] ^= table[from[i]];
}

Bytes parity(const std::vector<View>& sources, int row, int repairs, std::size_t size)
{
    Bytes out(size);
    for (std::size_t i = 0; i < sources.size(); ++i) add(out.data(), sources[i].first(std::min(size, sources[i].size())), weight(row, int(i), repairs));
    return out;
}

std::vector<Bytes> rebuild(const std::vector<View>& sources, const std::vector<Shard>& repairs, int repairCount)
{
    std::vector<int> missing;
    for (std::size_t i = 0; i < sources.size(); ++i) if (sources[i].empty()) missing.push_back(int(i));
    const std::size_t n = missing.size();
    if (!n || repairs.size() < n || sources.size() + repairCount > MaxShards) return {};
    const std::size_t size = repairs[0].data.size();
    for (const View s : sources) if (s.size() > size) return {};

    // One equation for each missing source: a repair with everything that did arrive taken out.
    std::vector<Bytes> right(n);
    std::vector<std::vector<std::uint8_t>> left(n, std::vector<std::uint8_t>(n));
    for (std::size_t r = 0; r < n; ++r) {
        const auto& repair = repairs[r];
        if (repair.data.size() != size) return {};
        right[r] = parity(sources, repair.index, repairCount, size);
        for (std::size_t i = 0; i < size; ++i) right[r][i] ^= repair.data[i];
        for (std::size_t c = 0; c < n; ++c) left[r][c] = weight(repair.index, missing[c], repairCount);
    }
    for (std::size_t c = 0; c < n; ++c) {
        std::size_t pivot = c;
        while (pivot < n && !left[pivot][c]) ++pivot;
        if (pivot == n) return {};
        std::swap(left[c], left[pivot]);
        std::swap(right[c], right[pivot]);
        const std::uint8_t k = F.inv(left[c][c]);
        for (auto& v : left[c]) v = F.mul(v, k);
        for (auto& v : right[c]) v = F.mul(v, k);
        for (std::size_t r = 0; r < n; ++r) {
            const std::uint8_t f = left[r][c];
            if (r == c || !f) continue;
            for (std::size_t i = 0; i < n; ++i) left[r][i] ^= F.mul(left[c][i], f);
            add(right[r].data(), right[c], f);
        }
    }
    return right;
}

} // namespace kumori::fec
