#pragma once
#include <cmath>
#include <memory>
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

#include "ribbon.hpp"
#include "rocksdb/stop_watch.h"
#include "lsf/learned_static_function.hpp"
#include "lsf/model_freq.hpp"
struct NativeIndex {
  using Storage=lsf::FilteredLSFStorage<lsf::BitWiseFilterCoding<lsf::FilterHuffmanCoderCSF>>;
  std::unique_ptr<lsf::ModelFreq> model;
  Storage storage;
  static uint64_t hash(google_bench::Key key){return XXH3_64bits(key.data(),key.size());}
  NativeIndex(const google_bench::Input& input,uint64_t) {
    std::vector<google_bench::Key> keys;std::vector<uint16_t> labels;
    keys.reserve(input.keys.size());labels.reserve(input.keys.size());
    for(size_t c=0;c<32;++c)for(auto key:input.sets[c]){keys.push_back(key);labels.push_back(c);}
    model=std::make_unique<lsf::ModelFreq>(labels,32);
    storage.build(keys.size(),32,[&](size_t i){return std::make_tuple(hash(keys[i]),labels[i],model->invoke({}));});
  }
  uint32_t lookup(google_bench::Key key){return uint32_t(storage.query(hash(key),model->invoke({})));}
  uint64_t bytes()const{return storage.size_in_bytes();}
  nlohmann::json details()const{return {{"variant","Ours (CSF): FilteredLSFStorage<BitWiseFilterCoding<FilterHuffmanCoderCSF>>"},{"model","ModelFreq"},{"native_storage_seed",42},{"string_hash","XXH3_64bits inside lookup"}};}
};
