#include "baselines/benchmark.hpp"
#include <memory>
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>
 
#define ribbon standard_ribbon
#include "candidates/fastfilter/src/ribbon/ribbon_impl.h"
#undef ribbon

namespace lookup::official {
namespace {
template<unsigned Bits> struct Settings {
  using Hash=uint64_t;using CoeffRow=__uint128_t;using ResultRow=uint8_t;
  using Index=uint32_t;using Key=uint64_t;using Seed=uint32_t;
  static constexpr bool kIsFilter=false,kHomogeneous=false,kUseSmash=false,
    kAllowZeroStarts=false,kFirstCoeffAlwaysOne=true;
  static constexpr Index kFixedNumColumns=Bits;
  static Hash HashFn(const Key& key,Seed seed) { return XXH3_64bits_withSeed(&key,sizeof(key),seed); }
};

inline double upstream_overhead(uint64_t n) {
  return std::max(-0.0176 + std::log(1.0 * n) * 1.4427 * 0.0038, 0.0);
}
template<unsigned Bits> class RibbonIndex {
  using Config=Settings<Bits>;
  using Solution=standard_ribbon::SerializableInterleavedSolution<Config>;
  uint32_t slots_;
  uint64_t bytes_;
  std::unique_ptr<char[]> storage_;
  Solution solution_;
  standard_ribbon::StandardHasher<Config> hasher_;
public:
  RibbonIndex(const Input& data,uint64_t seed)
    :slots_(Solution::RoundUpNumSlots(uint32_t(size_t(data.count + upstream_overhead(data.count) * data.count)))),
     bytes_(uint64_t(slots_)*Bits/8),storage_(new char[bytes_]{}),solution_(storage_.get(),bytes_) {
    std::vector<std::pair<Key,uint8_t>> input;input.reserve(data.count);
    for(unsigned c=0;c<data.sets.size();++c)for(Key key:data.sets[c])input.emplace_back(key,c);
    standard_ribbon::StandardBanding<Config> banding;
    if(!banding.ResetAndFindSeedToSolve(slots_,input.begin(),input.end(),seed&63,63))
      throw std::runtime_error("official Ribbon failed all 64 hash seeds");
    solution_.BackSubstFrom(banding);hasher_.SetOrdinalSeed(banding.GetOrdinalSeed());
  }
  uint32_t lookup(Key key) const { return solution_.PhsfQuery(key,hasher_); }
  uint64_t table_bytes() const { return bytes_; }
  uint64_t overflow_bytes() const { return 0; }
  uint64_t metadata_bytes() const { return sizeof(*this); }
};
template<unsigned Bits>json run_bits(const Input& data,const Options& o) {
  return benchmark(data,o,{{"algorithm","ribbon"},{"display_name","Ribbon"},
    {"source","FastFilter/fastfilter_cpp: src/ribbon/ribbon_impl.h"},
    {"result_bits",Bits},{"coefficient_bits",128},
    {"slots","upstream StandardRibbonFilter::GetNumSlots: n * (1 + max(-0.0176 + 0.0038 log2 n, 0)), rounded up to 128"},
    {"slot_overhead",upstream_overhead(data.count)},{"maximum_hash_seeds",64},{"hash","XXH3-64"},
    {"solution","official SerializableInterleavedSolution; kIsFilter=false"}},
    [&]{return RibbonIndex<Bits>(data,o.seed);});
}
}
json run_ribbon(const Input& data,const Options& o) {
  const auto bits=std::max(1u,unsigned(std::bit_width(data.sets.size()-1)));
  switch(bits) {
    case 1:return run_bits<1>(data,o);case 2:return run_bits<2>(data,o);
    case 3:return run_bits<3>(data,o);case 4:return run_bits<4>(data,o);
    case 5:return run_bits<5>(data,o);case 6:return run_bits<6>(data,o);
    case 7:return run_bits<7>(data,o);case 8:return run_bits<8>(data,o);
    default:throw std::invalid_argument("Ribbon comparison supports 1..256 classes");
  }
}
}
