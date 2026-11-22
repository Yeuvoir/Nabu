#include "baselines/stem2/uint64.hpp"
#include "baselines/othello/uint64.hpp"
#include "utils/measure.hpp"
#include "utils/hash.hpp"
#include "utils/build_timer.hpp"
#include <fstream>
#include <iostream>
#include <random>
#include <sched.h>
using nlohmann::json;
using namespace lookup;
namespace {
struct Options {
 std::string dataset="zipfian-5-12", algorithm="stem2", mode="mixed";
 uint64_t seed=1, passes=1, query_count=0;
 unsigned cpu=0;
 bool check_only=false;
};
Options parse(int argc,char** argv) {
 Options o;
 for(int i=1;i<argc;++i) {
  std::string key=argv[i];
  if(key=="--check-only") {o.check_only=true;continue;}
  if(key=="--help") {std::cout<<"multiclass-experiments --algorithm stem2|othello --dataset NAME --mode mixed|build --seed N --passes N --cpu N [--check-only]\n";std::exit(0);}
  if(++i==argc)throw std::invalid_argument("missing argument");
  std::string value=argv[i];
  if(key=="--dataset")o.dataset=value;
  else if(key=="--algorithm")o.algorithm=value;
  else if(key=="--mode")o.mode=value;
  else if(key=="--seed")o.seed=std::stoull(value);
  else if(key=="--passes")o.passes=std::stoull(value);
  else if(key=="--cpu")o.cpu=std::stoul(value);
  else throw std::invalid_argument("unsupported option: "+key);
 }
 if((o.algorithm!="stem2" && o.algorithm!="othello") || (o.mode!="mixed" && o.mode!="build") ||
    !o.passes || o.cpu>=CPU_SETSIZE || o.seed>UINT32_MAX || (o.mode=="build" && o.check_only))
  throw std::invalid_argument("invalid experiment configuration");
 return o;
}
std::string pin_cpu(const Options& o) {
  cpu_set_t allowed, single;
  CPU_ZERO(&allowed); CPU_ZERO(&single);
  if (sched_getaffinity(0,sizeof(allowed),&allowed)!=0 || !CPU_ISSET(o.cpu,&allowed))
    throw std::runtime_error("requested CPU is not in process affinity");
  CPU_SET(o.cpu,&single);
  if (sched_setaffinity(0,sizeof(single),&single)!=0) throw std::runtime_error("CPU pin failed");
  std::ifstream f("/sys/devices/system/cpu/cpu"+std::to_string(o.cpu)+"/cpufreq/scaling_governor");
  std::string governor="unavailable"; f>>governor;
  if (!o.check_only && governor!="performance")
    throw std::runtime_error("performance governor required for timed lookup; actual="+governor);
  return governor;
}

template<class Index> json run(Index& index,const Dataset& data,const Partition& shape,const Options& o) {
  uint64_t errors=0;
  for (size_t label=0; label<data.sets.size(); ++label)
    for (auto key:data.sets[label]) errors+=index.lookup(key)!=label;
  if (errors) throw std::runtime_error("classification errors: "+std::to_string(errors));
  json metrics={{"validated_keys",{data.count}},{"classification_errors",{errors}},
    {"classification_error_rate",{double(errors)/data.count}},
    {"accuracy",{1.0-double(errors)/data.count}},
    {"table_bytes",{index.table_bytes()}},{"overflow_bytes",{index.overflow_bytes()}},
    {"metadata_bytes",{index.metadata_bytes()}}};

  const auto keyed=index.table_bytes()+index.overflow_bytes();
  const auto bytes=keyed+index.metadata_bytes();
  metrics["lookup_bytes"]={bytes}; metrics["bits_per_key"]={8.0*keyed/data.count};
  metrics["bits_per_key_with_fixed"]={8.0*bytes/data.count};

  uint64_t excluded=0;
  if constexpr (requires { index.excluded_bytes(); }) excluded=index.excluded_bytes();
  metrics["excluded_resident_bytes"]={excluded};
  if (o.check_only) return {{"metric",metrics}};

  std::vector<Key> pool;
  if (o.mode!="mixed") pool=gather(data.sets,o.mode=="root-small" ? shape.branches[0].small : shape.branches[0].large);
  const auto count=o.query_count ? o.query_count : data.count;
  std::vector<Key> queries; queries.reserve(count);
  std::mt19937_64 rng(o.seed ^ UINT64_C(0xd1b54a32d192ed03));
  std::uniform_int_distribution<uint64_t> sample(0,(pool.empty() ? data.count : pool.size())-1);
  uint64_t expected=0, reference=0, stream_hash=0;
  for (uint64_t i=0; i<count; ++i) {
    const auto at=sample(rng); const auto key=pool.empty() ? at : pool[at];
    queries.push_back(key); reference+=data.label(key);
    expected+=data.label(key); stream_hash=mix64(stream_hash^key);
  }
  auto m=measure(index,queries,o.passes,expected);
  metrics["operations"]={m.operations}; metrics["elapsed_ns"]={m.elapsed_ns};
  metrics["lookup_mops"]={1000.0*m.operations/m.elapsed_ns};
  metrics["ns_per_lookup"]={double(m.elapsed_ns)/m.operations};
  metrics["checksum"]={m.checksum};
  return {{"metric",metrics},{"query_stream_hash",std::to_string(stream_hash)},
          {"query_count",count},{"expected_checksum",expected*o.passes},
          {"reference_checksum",reference*o.passes}};
}

void describe_result(json& result, const Dataset& data, const Options& o, const std::string& governor) {
    result["config"]={{"experiment","lookup"},{"algorithm",o.algorithm},{"dataset",o.dataset},
      {"seed",o.seed},{"mode",o.mode},{"passes",o.passes},{"query_count",o.query_count ? o.query_count : data.count},
      {"cpu",o.cpu},{"threads",1},{"check_only",o.check_only},{"key_generator","upstream-sequential-uint64"},
      {"query_generator","uniform-with-replacement-mt19937-64"},{"warmup_passes",2},
      {"hash","upstream-farmhash64"}};
    result["config"]["layout"]="upstream-stem2-bgs";
    result["config"]["classification_semantics"]="exact-known-keys";

    if (o.algorithm=="othello") {
      result["config"]["layout"]="upstream-general-othello-multiclass";
      result["config"]["upstream_repository"]="https://github.com/QianLabUCSC/Ludo";
      result["config"]["hash"]="upstream-farmhash64-two-cell-xor";
      result["config"]["value_storage_bits"]=othello_value_bits(data.sets.size());
      result["config"]["value_type"]=othello_value_bits(data.sets.size())<=8 ? "uint8_t" : "uint16_t";
      result["config"]["value_width_policy"]="ceil-log2-classes";
      result["config"]["digest_bits"]=0;
      result["config"]["compact"]=true;
      result["config"]["array_a_ratio"]=1.33334;
      result["config"]["array_b_ratio"]=1;
      result["config"]["max_rehash"]=50;
      result["config"]["maintain_dp_during_build"]=false;
      result["config"]["maintain_disjoint_set"]=true;
      result["config"]["randomized_values"]=false;
    }

    result["dataset_source"]=data.source; result["set_sizes"]=data.sizes;
    result["key_count"]=data.count; result["governor"]=governor;
    result["compiler"]=__VERSION__;
}

json run_build(Dataset& data, const Options& o) {
  Options check=o; check.check_only=o.check_only || o.mode=="build"; check.mode="mixed";
  BuildTimer timer;
  json result;
  if (o.algorithm=="stem2") {
    timer.restart();
    auto control=partition_control(data.sets,o.seed);
    timer.lap("partition");
    const auto shape=extract_partition(*control);
    timer.restart();
    Stem2 index(*control,data.sets,shape,&timer);
    result=run(index,data,shape,check);
  } else {
    timer.restart();
    result=with_othello(data.sets,o.seed,[&](auto& index) {
      auto row=run(index,data,Partition{},check);
      row["array_cells"]={{"a",index.a_cells()},{"b",index.b_cells()}};
      return row;
    },&timer);
  }
  const auto ns=timer.total();
  if (!ns) throw std::runtime_error("nonpositive construction interval");
  auto& m=result["metric"];
  m["build_ns"]={ns};
  m["build_ms"]={ns/1e6};
  m["build_ns_per_key"]={double(ns)/data.count};
  json phases=json::array();
  for (const auto& [name,phase_ns]:timer.phases) { m["build_"+name+"_ns"]={phase_ns}; phases.push_back(name); }
  result["build_phases"]=phases;

  uint64_t input=mix64(data.count);
  for (auto size:data.sizes) input=mix64(input^size);
  result["build_input_hash"]=std::to_string(input);
  return result;
}

}
int main(int argc,char** argv) {
 try {
  auto o=parse(argc,argv);const auto governor=pin_cpu(o);Dataset data(o.dataset);
  auto result=run_build(data,o);
  describe_result(result,data,o,governor);
  result["config"]["experiment"]=o.mode=="build"?"build":"lookup-and-build";
  result["config"]["timed_region"]="input preparation, native construction and data-plane export; validation and dataset generation excluded";
  std::cout<<"RESULT_JSON "<<result.dump()<<'\n';
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
