#pragma once
#include <bit>
#include <algorithm>
#include <cstdint>
#include <vector>
#include "utils/json.hpp"
#include "utils/hash.hpp"
#include "utils/measure.hpp"
#include "utils/build_timer.hpp"
#include <random>
#include <string>

namespace lookup::official {
using nlohmann::json;
using Key=uint64_t;

struct Input {
  const std::string& name;
  const std::string& source;
  const std::vector<uint64_t>& sizes;
  const std::vector<std::vector<Key>>& sets;
  const std::vector<uint64_t>& ends;
  uint64_t count;
  uint32_t label(Key key) const {
    if(key>=count)throw std::out_of_range("unknown key");
    return std::upper_bound(ends.begin(),ends.end(),key)-ends.begin();
  }
};
struct Options {
  uint64_t seed=1, passes=1;
  unsigned cpu=6;
  bool check_only=false;
  std::string mode="mixed", governor="performance";
};
json run_ribbon(const Input&,const Options&);
json run_burr(const Input&,const Options&);

template<class Factory> json benchmark(const Input& data,const Options& o,json cfg,Factory factory) {
  BuildTimer timer;
  timer.restart();
  auto index=factory();
  timer.lap("build");
  uint64_t errors=0;
  for(size_t c=0;c<data.sets.size();++c)
    for(Key k:data.sets[c]) errors+=index.lookup(k)!=c;
  if(errors) throw std::runtime_error("classification errors: "+std::to_string(errors));
  const auto ns=timer.total();
  json m={{"validated_keys",{data.count}},{"classification_errors",{errors}},
    {"table_bytes",{index.table_bytes()}},{"overflow_bytes",{index.overflow_bytes()}},
    {"metadata_bytes",{index.metadata_bytes()}},
    {"bits_per_key",{8.0*(index.table_bytes()+index.overflow_bytes())/data.count}},
    {"bits_per_key_total",{8.0*(index.table_bytes()+index.overflow_bytes()+index.metadata_bytes())/data.count}},
    {"build_ns",{ns}},{"build_ms",{ns/1e6}},{"build_build_ns",{ns}},
    {"build_ns_per_key",{double(ns)/data.count}}};
  cfg.update({{"experiment",o.mode=="build"?"build":"lookup-and-build"},
    {"dataset",data.name},{"seed",o.seed},{"mode",o.mode},{"cpu",o.cpu},{"threads",1},
    {"check_only",o.check_only},{"measurement_tier","formal"},
    {"key_generator","sequential-uint64"},{"updates","static-only"},
    {"timed_region","constructor including input preparation and temporary-buffer teardown; dataset generation and validation untimed"}});
  uint64_t input=mix64(data.count);
  for(auto size:data.sizes) input=mix64(input^size);
  json result={{"config",cfg},{"metric",m},{"key_count",data.count},{"set_sizes",data.sizes},
    {"dataset_source",data.source},{"governor",o.governor},{"build_phases",{"build"}},
    {"build_input_hash",std::to_string(input)}};
  if(o.mode!="build" && !o.check_only) {
    std::vector<Key> queries; queries.reserve(data.count);
    std::mt19937_64 rng(o.seed ^ UINT64_C(0xd1b54a32d192ed03));
    std::uniform_int_distribution<uint64_t> sample(0,data.count-1);
    uint64_t expected=0,stream=0;
    for(uint64_t i=0;i<data.count;++i) {
      const Key k=sample(rng); queries.push_back(k);
      expected+=data.label(k);stream=mix64(stream^k);
    }
    const auto timed=measure(index,queries,o.passes,expected);
    auto& metric=result["metric"];
    metric["operations"]={timed.operations};metric["elapsed_ns"]={timed.elapsed_ns};
    metric["lookup_mops"]={1000.0*timed.operations/timed.elapsed_ns};
    metric["ns_per_lookup"]={double(timed.elapsed_ns)/timed.operations};
    metric["checksum"]={timed.checksum};
    result["query_stream_hash"]=std::to_string(stream);result["query_count"]=data.count;
    result["expected_checksum"]=expected*o.passes;result["reference_checksum"]=expected*o.passes;
    result["config"].update({{"passes",o.passes},{"query_count",data.count},{"warmup_passes",2},
      {"query_generator","uniform-with-replacement-mt19937-64"}});
  }
  return result;
}
}
