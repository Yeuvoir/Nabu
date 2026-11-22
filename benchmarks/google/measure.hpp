#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace lookup {
struct Measurement { uint64_t operations, elapsed_ns, checksum, start_monotonic_ns, stop_monotonic_ns; };

inline void compiler_barrier() { asm volatile("" ::: "memory"); }
template<class Index, class QueryKey> uint64_t query_pass(Index& index, const std::vector<QueryKey>& keys) {
  uint64_t sum=0;
  for (auto key: keys) sum+=index.lookup(key);
  asm volatile("" : "+r"(sum) : : "memory");
  return sum;
}
template<class Index, class QueryKey> Measurement measure(Index& index, const std::vector<QueryKey>& keys,
                                         uint64_t passes, uint64_t expected_sum) {
  if (keys.empty() || !passes || passes>UINT64_MAX/keys.size() ||
      (expected_sum && passes>UINT64_MAX/expected_sum))
    throw std::invalid_argument("invalid lookup operation/checksum budget");
  for (int i=0; i<2; ++i)
    if (query_pass(index,keys)!=expected_sum) throw std::runtime_error("warmup checksum mismatch");
  compiler_barrier();
  const auto start=std::chrono::steady_clock::now();
  uint64_t sum=0;
  for (uint64_t pass=0; pass<passes; ++pass) {
    compiler_barrier(); sum+=query_pass(index,keys);
  }
  compiler_barrier();
  const auto stop=std::chrono::steady_clock::now();
  const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(stop-start).count();
  if (sum!=expected_sum*passes) throw std::runtime_error("timed checksum mismatch");
  if (ns<=0) throw std::runtime_error("nonpositive measured interval");
  return {keys.size()*passes,static_cast<uint64_t>(ns),sum,
          static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(start.time_since_epoch()).count()),
          static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(stop.time_since_epoch()).count())};
}
}
