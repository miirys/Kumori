#pragma once

#include "stream/Bytes.h"

// Reed-Solomon over bytes, the way NVIDIA's encoder fills its repair packets: a Cauchy matrix in
// the field with polynomial 0x11d.
namespace kumori::fec {

constexpr int MaxShards = 255;

struct Shard {
    int index;
    View data;
};

// What repair packet `row` of `repairs` should hold for these sources.
Bytes parity(const std::vector<View>& sources, int row, int repairs, std::size_t size);

// Works the missing sources out from as many repairs. `sources` has an empty view for each missing
// one. The result has them in order, or is empty when it cannot be done.
std::vector<Bytes> rebuild(const std::vector<View>& sources, const std::vector<Shard>& repairs, int repairCount);

} // namespace kumori::fec
