#include "paper.hpp"

namespace {
struct PaperIndex {
    const VirtualLookup& index;
    const std::vector<std::string>& keys;
    uint32_t lookup(uint32_t position) const { return index.lookup(keys[position]); }
};
}

lookup::Measurement measure_paper(const VirtualLookup& index, const std::vector<std::string>& keys,
                                  const std::vector<uint32_t>& order, uint64_t passes, uint64_t expected) {
    PaperIndex paper{index, keys};
    return lookup::measure(paper, order, passes, expected);
}
