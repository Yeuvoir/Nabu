#pragma once
#include <cmath>
#include <memory>
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

#include "baselines/othello/string_hash.hpp"
#include "candidates/othello_native/Othello/data_plane_othello.h"
struct NativeIndex {
  using Key=google_bench::Key;
  using Control=othello_native::ControlPlaneOthello<Key,uint8_t,5>;
  using Data=othello_native::DataPlaneOthello<Key,uint8_t,5>;

  std::unique_ptr<Data> data;
  NativeIndex(const google_bench::Input& input,uint64_t seed) {
    std::srand(unsigned(seed));
    std::vector<Key> keys;std::vector<uint8_t> labels;
    keys.reserve(input.keys.size());labels.reserve(input.keys.size());
    for(size_t c=0;c<32;++c)for(auto key:input.sets[c]){keys.push_back(key);labels.push_back(c);}
    Control control(uint32_t(keys.size()),true,keys,labels);

    data=std::make_unique<Data>(control);
  }
  uint32_t lookup(Key key)const {
    return data->lookUp(key);

  }
  uint64_t bytes()const {
    return data->mem.capacity()*sizeof(uint64_t);

  }
  nlohmann::json details()const {
    nlohmann::json result={{"result_bits",5},{"hash","native seeded FarmHash of string bytes; string_view access adapter"}};
    return result;
  }
};
