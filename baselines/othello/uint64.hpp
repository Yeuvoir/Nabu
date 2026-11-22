#pragma once
#include "datasets/dataset.hpp"
#include "utils/build_timer.hpp"
#include "candidates/othello/othello.hpp"
#include <bit>
#include <limits>
#include <memory>
#include <type_traits>

namespace lookup {
inline unsigned othello_value_bits(size_t classes) {
  if (!classes || classes>512)
    throw std::invalid_argument("Othello supports 1–512 labels in this experiment");
  return std::max(1u, unsigned(std::bit_width(classes - 1)));
}

template<class Value, unsigned Bits=sizeof(Value)*8> class Othello {
  static_assert(std::is_same_v<Value,uint8_t> || std::is_same_v<Value,uint16_t>);
  using Control=othello_native::ControlPlaneOthello<Key,Value,Bits>;
  using Data=othello_native::DataPlaneOthello<Key,Value,Bits>;
  std::unique_ptr<Data> data_;
 public:
  static constexpr unsigned value_storage_bits=Bits;

  Othello(const Sets& sets,uint64_t seed,BuildTimer* timer=nullptr) {
    const auto count=std::accumulate(sets.begin(),sets.end(),uint64_t{},
      [](uint64_t total,const auto& set) { return total+set.size(); });
    if (sets.empty() || sets.size()>512 ||
        sets.size()>(uint64_t(1)<<Bits) || !count || count>UINT32_MAX)
      throw std::invalid_argument("Othello capacity/label width exceeded");
    std::vector<Key> keys; keys.reserve(count);
    std::vector<Value> values; values.reserve(count);
    for (size_t label=0;label<sets.size();++label)
      for (Key key:sets[label]) { keys.push_back(key);values.push_back(static_cast<Value>(label)); }
    if (timer) timer->lap("input");
    std::srand(static_cast<unsigned>(seed));

    Control control(static_cast<uint32_t>(count),true,keys,values);
    if (timer) timer->lap("control");
    data_=std::make_unique<Data>(control);
    if (timer) timer->lap("export");
  }
  inline uint32_t lookup(Key key) const { return data_->lookUp(key); }
  uint64_t table_bytes() const { return data_->mem.capacity()*sizeof(uint64_t); }
  uint64_t overflow_bytes() const { return 0; }

  uint64_t metadata_bytes() const {
    return sizeof(*this)+sizeof(Data)+data_->lock.capacity();
  }

  uint64_t excluded_bytes() const { return data_->versions.capacity(); }
  uint32_t a_cells() const { return data_->ma; }
  uint32_t b_cells() const { return data_->mb; }
};

template<class Fn> decltype(auto) with_othello(const Sets& sets,uint64_t seed,Fn&& fn,BuildTimer* timer=nullptr) {
  switch (othello_value_bits(sets.size())) {
    case 1: { Othello<uint8_t,1> index(sets,seed,timer); return fn(index); }
    case 2: { Othello<uint8_t,2> index(sets,seed,timer); return fn(index); }
    case 3: { Othello<uint8_t,3> index(sets,seed,timer); return fn(index); }
    case 4: { Othello<uint8_t,4> index(sets,seed,timer); return fn(index); }
    case 5: { Othello<uint8_t,5> index(sets,seed,timer); return fn(index); }
    case 6: { Othello<uint8_t,6> index(sets,seed,timer); return fn(index); }
    case 7: { Othello<uint8_t,7> index(sets,seed,timer); return fn(index); }
    case 8: { Othello<uint8_t,8> index(sets,seed,timer); return fn(index); }
    case 9: { Othello<uint16_t,9> index(sets,seed,timer); return fn(index); }
    default: throw std::invalid_argument("packed value width out of range");
  }
}
}
