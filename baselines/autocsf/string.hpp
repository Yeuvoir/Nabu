#pragma once

#include "src/construct/Construct.h"
#include "src/construct/Csf.h"
#include "src/construct/filter/AutoFilterSelection.h"
#include <unordered_map>

struct NativeIndex {
  caramel::CsfPtr<uint32_t> index;
  double dominant_fraction = 0, distinct_fraction = 0, lower_bound = 0;
  int bloom_bits = 0, bloom_hashes = 0;

  NativeIndex(const google_bench::Input& input, uint64_t) {
    std::vector<std::string> keys;
    std::vector<uint32_t> values;
    keys.reserve(input.keys.size());
    values.reserve(input.keys.size());
    std::unordered_map<uint32_t, uint64_t> frequencies;
    for (uint32_t label = 0; label < input.sets.size(); ++label) {
      for (const auto key : input.sets[label]) {
        keys.emplace_back(key.data(), key.size());
        values.push_back(label);
        ++frequencies[label];
      }
    }
    uint64_t highest = 0;
    for (const auto& entry : frequencies) highest = std::max(highest, entry.second);
    dominant_fraction = double(highest) / double(values.size());
    distinct_fraction = double(frequencies.size()) / double(values.size());
    const auto selected = caramel::bestDiscreteBloomAllK(dominant_fraction, distinct_fraction);
    lower_bound = selected.lb;
    caramel::PreFilterConfigPtr filter = nullptr;
    if (selected.lb > 0) {
      bloom_bits = selected.bpe;
      bloom_hashes = selected.k;
      filter = std::make_shared<caramel::BloomPreFilterConfig>(bloom_bits, bloom_hashes);
    }
    index = caramel::constructCsf<uint32_t>(keys, values, filter, false);
  }

  uint32_t lookup(google_bench::Key key) const {
    return index->query(key.data(), key.size());
  }

  uint64_t bytes() const {
    const auto stats = index->getStats();

    return stats.solution_bytes + stats.filter_bytes +
           stats.bucket_stats.num_buckets * (sizeof(uint32_t) + 13);
  }

  nlohmann::json details() const {
    const auto stats = index->getStats();
    return {{"method", "AutoCSF"},
            {"repository", "https://github.com/detorresramos/AutoCSF-Benchmarks"},
            {"configuration", "author AutoCSF bestDiscreteBloomAllK + CaramelDB constructCsf<uint32_t>; no OpenMP"},
            {"keys", "original variable-length string bytes; no prehashing"},
            {"hash", "native CaramelDB SpookyHash128"},
            {"construction_scope", "owned string/value conversion, value profile, AutoCSF decision, native construction and temporary teardown"},
            {"alpha", dominant_fraction}, {"n_over_N", distinct_fraction},
            {"lower_bound", lower_bound},
            {"prefilter", bloom_bits ? "bloom" : "none"},
            {"bloom_bits_per_element", bloom_bits}, {"bloom_hashes", bloom_hashes},
            {"buckets", stats.bucket_stats.num_buckets},
            {"solution_bytes", stats.solution_bytes}, {"filter_bytes", stats.filter_bytes},
            {"native_metadata_bytes", stats.metadata_bytes},
            {"scalable_bucket_metadata_bytes", stats.bucket_stats.num_buckets * (sizeof(uint32_t) + 13)}};
  }
};
