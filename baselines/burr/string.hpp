#pragma once
#include <cmath>
#include <memory>
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

#include "candidates/burr/ribbon.hpp"
struct BurrConfig:ribbon::FastRetrievalConfig<5,google_bench::Key> {
  static constexpr bool log=false,kUseMHC=false;
};
struct NativeIndex {
  ribbon::ribbon_filter<2,BurrConfig> native;
  NativeIndex(const google_bench::Input& input,uint64_t seed):native(std::max(size_t(1),size_t(input.keys.size()*.965)),.965,seed) {
    std::vector<std::pair<google_bench::Key,BurrConfig::ResultRow>> pairs;pairs.reserve(input.keys.size());
    for(size_t c=0;c<32;++c)for(auto key:input.sets[c])pairs.emplace_back(key,c);
    if(!native.AddRange(pairs.begin(),pairs.end()))throw std::runtime_error("BuRR construction failed");
    native.BackSubst();
  }
  uint32_t lookup(google_bench::Key key)const{return native.QueryRetrieval(key);}
  uint64_t bytes()const{return native.Size();}
  nlohmann::json details()const{return {{"result_bits",5},{"recursive_levels",2},{"slots_per_item",.965},{"master_hash_codes",false},{"hash","native XXH3 byte hashing"}};}
};
