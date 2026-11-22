#pragma once
#include "benchmarks/google/measure.hpp"
#include <string>

struct VirtualLookup {
    virtual ~VirtualLookup() = default;
    virtual uint32_t lookup(const std::string& key) const = 0;
};

lookup::Measurement measure_paper(const VirtualLookup& index, const std::vector<std::string>& keys,
                                  const std::vector<uint32_t>& order, uint64_t passes, uint64_t expected);
