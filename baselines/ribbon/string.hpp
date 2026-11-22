#pragma once
#include <cmath>
#include <memory>
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

#define ribbon standard_ribbon
#include "candidates/fastfilter/src/ribbon/ribbon_impl.h"
#undef ribbon
struct RibbonSettings {
  using Hash=uint64_t;using CoeffRow=__uint128_t;using ResultRow=uint8_t;
  using Index=uint32_t;using Key=google_bench::Key;using Seed=uint32_t;
  static constexpr bool kIsFilter=false,kHomogeneous=false,kUseSmash=false,kAllowZeroStarts=false,kFirstCoeffAlwaysOne=true;
  static constexpr Index kFixedNumColumns=5;
  static Hash HashFn(const Key& key,Seed seed){return XXH3_64bits_withSeed(key.data(),key.size(),seed);}
};
struct NativeIndex {
  using Solution=standard_ribbon::SerializableInterleavedSolution<RibbonSettings>;
  uint32_t slots;
  uint64_t size;
  std::unique_ptr<char[]> storage;
  Solution solution;
  standard_ribbon::StandardHasher<RibbonSettings> hasher;
  NativeIndex(const google_bench::Input& input,uint64_t seed):
    slots(Solution::RoundUpNumSlots(uint32_t(size_t(input.keys.size()*(1+std::max(-.0176+std::log(double(input.keys.size()))*1.4427*.0038,0.)))))),
    size(uint64_t(slots)*5/8),storage(new char[size]{}),solution(storage.get(),size) {
    std::vector<std::pair<google_bench::Key,uint8_t>> pairs;pairs.reserve(input.keys.size());
    for(size_t c=0;c<32;++c)for(auto key:input.sets[c])pairs.emplace_back(key,uint8_t(c));
    standard_ribbon::StandardBanding<RibbonSettings> banding;
    if(!banding.ResetAndFindSeedToSolve(slots,pairs.begin(),pairs.end(),seed&63,63))throw std::runtime_error("Ribbon seed search exhausted");
    solution.BackSubstFrom(banding);hasher.SetOrdinalSeed(banding.GetOrdinalSeed());
  }
  uint32_t lookup(google_bench::Key key)const{return solution.PhsfQuery(key,hasher);}
  uint64_t bytes()const{return size;}
  nlohmann::json details()const{return {{"coefficient_bits",128},{"result_bits",5},{"slots",slots},{"hash","XXH3_64bits_withSeed"}};}
};
