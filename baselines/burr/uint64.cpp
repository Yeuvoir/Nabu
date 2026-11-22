#include "baselines/benchmark.hpp"
#include "candidates/burr/ribbon.hpp"

namespace lookup::official {
namespace {
template<unsigned Bits> struct QuietConfig : ribbon::FastRetrievalConfig<Bits,Key> {
  static constexpr bool log=false;
};
template<unsigned Bits> class BurrIndex {
  using Config=QuietConfig<Bits>;
  using Native=ribbon::ribbon_filter<2,Config>;
  Native native_;
public:
  BurrIndex(const Input& data,uint64_t seed)
    :native_(std::max<size_t>(1,size_t(data.count*.965)),.965,seed) {
    std::vector<std::pair<Key,typename Config::ResultRow>> input;input.reserve(data.count);
    for(unsigned c=0;c<data.sets.size();++c)for(Key key:data.sets[c])input.emplace_back(key,c);
    if(!native_.AddRange(input.begin(),input.end()))throw std::runtime_error("official BuRR construction failed");
    native_.BackSubst();
  }
  uint32_t lookup(Key key) const { return native_.QueryRetrieval(key); }
  uint64_t table_bytes() const { return native_.Size(); }
  uint64_t overflow_bytes() const { return 0; }
  uint64_t metadata_bytes() const { return sizeof(*this); }
};
template<unsigned Bits>json run_bits(const Input& data,const Options& o) {
  return benchmark(data,o,{{"algorithm","burr"},{"display_name","BuRR"},
    {"source","lorenzhs/BuRR: ribbon.hpp"},{"configuration","FastRetrievalConfig (log=false)"},
    {"result_bits",Bits},{"coefficient_bits",64},{"depth",2},{"slots_per_key",.965},
    {"hash","official XXH3 master hash codes"},
    {"solution","official interleaved solution including scalable threshold metadata and all recursive levels"}},
    [&]{return BurrIndex<Bits>(data,o.seed);});
}
}
json run_burr(const Input& data,const Options& o) {
  const auto bits=std::max(1u,unsigned(std::bit_width(data.sets.size()-1)));
  switch(bits) {
    case 1:return run_bits<1>(data,o);case 2:return run_bits<2>(data,o);
    case 3:return run_bits<3>(data,o);case 4:return run_bits<4>(data,o);
    case 5:return run_bits<5>(data,o);case 6:return run_bits<6>(data,o);
    case 7:return run_bits<7>(data,o);case 8:return run_bits<8>(data,o);
    default:throw std::invalid_argument("BuRR comparison supports 1..256 classes");
  }
}
}
