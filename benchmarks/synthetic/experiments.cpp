#if defined(NABU_ABLATION)
#include "nabu/variants.hpp"
namespace implementation = nabu_variants;
#else
#include "nabu/nabu.hpp"
namespace implementation = nabu;
#endif
#ifndef NABU_VARIANT
#define NABU_VARIANT "full"
#endif
#include "datasets/dataset.hpp"
#include "utils/json.hpp"
#include "utils/hash.hpp"
#include "utils/measure.hpp"
#include "utils/build_timer.hpp"
#include "baselines/benchmark.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <random>
#include <sched.h>
#include <string>

using nlohmann::json;
using lookup::Dataset;
using lookup::Key;
using lookup::mix64;

namespace {
using Index = implementation::Nabu<>;
using Report = implementation::BuildReport;
using IndexOptions = implementation::Options;
struct Options {
  std::string dataset="zipfian-5-12", mode="mixed", algorithm="nabu";
  uint64_t seed=1, passes=1;
  unsigned cpu=6;
  bool check_only=false;
  bool index_options_set=false;
  IndexOptions index_options;
};
uint64_t number(const std::string& s) {
  if (s.empty() || s.find_first_not_of("0123456789")!=std::string::npos)
    throw std::invalid_argument("expected unsigned integer: "+s);
  return std::stoull(s);
}
double positive_real(const std::string& s) {
  size_t pos=0;
  const double value=std::stod(s,&pos);
  if (pos!=s.size() || !std::isfinite(value) || value<=0)
    throw std::invalid_argument("expected positive finite number: "+s);
  return value;
}
Options parse(int argc,char** argv) {
  Options o;
  for (int i=1;i<argc;++i) {
    const std::string a=argv[i];
    if (a=="--check-only") { o.check_only=true; continue; }
    if (a=="--help") {
      std::cout<<"experiments --algorithm nabu|ribbon|burr --dataset NAME --mode mixed|build --seed N --passes N --cpu N [--check-only]\n"
        "  nabu options: [--levels N] [--load X] [--last-load X] [--margin N] [--max-len N] [--build-threads N]\n";
      std::exit(0);
    }
    if (++i==argc) throw std::invalid_argument("missing value for "+a);
    const std::string v=argv[i];
    if (a=="--dataset") o.dataset=v;
    else if (a=="--algorithm") o.algorithm=v;
    else if (a=="--mode") o.mode=v;
    else if (a=="--seed") o.seed=number(v);
    else if (a=="--passes") o.passes=number(v);
    else if (a=="--cpu") { const auto n=number(v); if(n>=CPU_SETSIZE) throw std::invalid_argument("CPU out of range"); o.cpu=n; }
    else if (a=="--build-threads") {
      const auto n=number(v);
      if(!n || n>1024)throw std::invalid_argument("build thread count out of range");
      o.index_options_set=true;
      o.index_options.threads=unsigned(n);
    }
    else if (a=="--load" || a=="--last-load") {
      o.index_options_set=true;
      if (a=="--load") o.index_options.load=positive_real(v);
      else o.index_options.last_load=positive_real(v);
    }
    else if (a=="--levels" || a=="--margin" || a=="--max-len") {
      const auto n=number(v);
      if (n>UINT32_MAX || (a=="--levels" && !n) ||
          (a=="--margin" && n>Index::kSolutionBits) ||
          (a=="--max-len" && (!n || n>Index::kMaxCodeLength)))
        throw std::invalid_argument("index option out of range: "+a);
      o.index_options_set=true;
      if (a=="--levels") o.index_options.levels=n;
      else if (a=="--margin") o.index_options.margin=n;
      else o.index_options.max_len=n;
    }
    else throw std::invalid_argument("unknown argument: "+a);
  }
  if (!o.passes || o.seed>UINT32_MAX || (o.mode!="mixed" && o.mode!="build") || (o.check_only && o.mode=="build"))
    throw std::invalid_argument("invalid workload settings");
  if(o.algorithm!="nabu" && o.algorithm!="ribbon" && o.algorithm!="burr")
    throw std::invalid_argument("unknown algorithm");
  if (o.algorithm!="nabu" && o.index_options_set)
    throw std::invalid_argument("index options are only available for nabu");
  return o;
}
std::string pin_cpu(const Options& o) {
  cpu_set_t allowed, single;
  CPU_ZERO(&allowed); CPU_ZERO(&single);
  if (sched_getaffinity(0,sizeof(allowed),&allowed) || !CPU_ISSET(o.cpu,&allowed))
    throw std::runtime_error("requested CPU is not in process affinity");
  CPU_SET(o.cpu,&single);
  if (sched_setaffinity(0,sizeof(single),&single)) throw std::runtime_error("CPU pin failed");
  std::ifstream f("/sys/devices/system/cpu/cpu"+std::to_string(o.cpu)+"/cpufreq/scaling_governor");
  std::string governor="unavailable"; f>>governor;
  if (!o.check_only && governor!="performance") throw std::runtime_error("performance governor required");
  return governor;
}
json run(const Dataset& data,const Options& o,const std::string& governor) {
  IndexOptions defaults=o.index_options;
#if defined(NABU_UNBOUNDED)
  defaults.unbounded = true;
#endif
  Report report;
  lookup::BuildTimer timer;
  timer.restart();
  Index index(data.sets,o.seed,defaults,&report);
  timer.lap("build");
  uint64_t errors=0;
  for (size_t c=0;c<data.sets.size();++c)
    for (Key k:data.sets[c]) errors+=index.lookup(k)!=c;
  if (errors) throw std::runtime_error("classification errors: "+std::to_string(errors));
  json m={{"validated_keys",{data.count}},{"classification_errors",{errors}},
    {"table_bytes",{index.table_bytes()}},{"overflow_bytes",{index.overflow_bytes()}},
    {"metadata_bytes",{index.metadata_bytes()}},
    {"space_bytes",{index.space_bytes()}},
    {"fallback_keys",{report.fallback}},
    {"fallback_fraction",{100.0*report.fallback/data.count}},
    {"first_level_hit",{100.0*(1.0-double(report.levels[0].bumped)/data.count)}},
    {"bits_per_key",{8.0*(index.table_bytes()+index.overflow_bytes())/data.count}},
    {"bits_per_key_total",{8.0*(index.table_bytes()+index.overflow_bytes()+index.metadata_bytes())/data.count}}};
  json cfg={{"experiment",o.mode=="build"?"build":"lookup-and-build"},{"algorithm","nabu"},
    {"display_name","Nabu"},{"dataset",o.dataset},{"seed",o.seed},{"mode",o.mode},
    {"cpu",o.cpu},{"threads",1},{"check_only",o.check_only},{"measurement_tier","formal"},
    {"key_generator","sequential-uint64"},{"source","include/nabu/nabu.hpp"},
    {"layout","64-byte lines: Huffman depth planes (440 bits) + 64-bit shared region + 8-bit bump threshold"},
    {"hash","RapidHash master code; aes3x4 coefficient state"},{"kernel",Index::kernel_name()},
    {"load",defaults.load},{"last_load",defaults.last_load},{"levels",defaults.levels},{"updates","static-only"}};
  cfg["max_len_option"]=defaults.max_len; cfg["max_code_length"]=index.max_code_length(); cfg["plane_bits"]=index.plane_bits();
  cfg["implementation"]="Nabu"; cfg["variant"]=NABU_VARIANT;
  cfg["shared_bits"]=64; cfg["margin"]=defaults.margin; cfg["build_threads"]=defaults.threads;
#if defined(NABU_ABLATION)
  cfg["source"]="include/nabu/variants.hpp";
  cfg["unbounded"]=defaults.unbounded;
#endif
#if defined(AB_NO_T)
  cfg["shared_bits"]=0;
  cfg["layout"]="64-byte lines: Huffman depth planes (504 bits) + 8-bit bump threshold";
#endif
  json result={{"config",cfg},{"metric",m},{"key_count",data.count},{"set_sizes",data.sizes},
    {"dataset_source",data.source},{"governor",governor},
    {"h0",report.h0},{"average_code_length",report.avg_len},{"max_code_length",report.max_len},
    {"fallback_keys",report.fallback},{"levels",json::array()}};
  for(const auto& l:report.levels) {
    json lv={{"keys",l.keys},{"lines",l.lines},{"bits",l.bits},{"stored_bits",l.stored_bits},{"bumped",l.bumped}};
    lv["solves"]=l.solves;
    result["levels"].push_back(lv);
  }
  {
    const auto ns=timer.total();
    result["metric"]["build_ns"]={ns}; result["metric"]["build_ms"]={ns/1e6};
    result["metric"]["build_build_ns"]={ns};
    result["metric"]["build_ns_per_key"]={double(ns)/data.count};
    result["build_phases"]={"build"};
    uint64_t input=mix64(data.count);
    for(auto size:data.sizes) input=mix64(input^size);
    result["build_input_hash"]=std::to_string(input);
    result["config"]["timed_region"]="whole constructor: Huffman coding, per-line depth-plane elimination and shared-region solve, back substitution, fallback; construction-buffer teardown included; dataset generation and known-key validation untimed";
  }
  if (o.mode!="build" && !o.check_only) {
    std::vector<Key> queries; queries.reserve(data.count);
    std::mt19937_64 rng(o.seed ^ UINT64_C(0xd1b54a32d192ed03));
    std::uniform_int_distribution<uint64_t> sample(0,data.count-1);
    uint64_t expected=0, stream_hash=0;
    for(uint64_t i=0;i<data.count;++i) {
      const Key key=sample(rng); queries.push_back(key);
      expected+=data.label(key); stream_hash=mix64(stream_hash^key);
    }
    const auto timed=lookup::measure(index,queries,o.passes,expected);
    auto& metric=result["metric"];
    metric["operations"]={timed.operations}; metric["elapsed_ns"]={timed.elapsed_ns};
    metric["lookup_mops"]={1000.0*timed.operations/timed.elapsed_ns};
    metric["ns_per_lookup"]={double(timed.elapsed_ns)/timed.operations};
    metric["checksum"]={timed.checksum};
    result["query_stream_hash"]=std::to_string(stream_hash);
    result["query_count"]=data.count;
    result["expected_checksum"]=expected*o.passes;
    result["reference_checksum"]=expected*o.passes;
    result["config"]["passes"]=o.passes;
    result["config"]["query_count"]=data.count;
    result["config"]["warmup_passes"]=2;
    result["config"]["query_generator"]="uniform-with-replacement-mt19937-64";
  }
  return result;
}
}
int main(int argc,char** argv) {
  try {
    const auto o=parse(argc,argv);
    const auto governor=pin_cpu(o);
    const Dataset data(o.dataset);
    json result;
    if(o.algorithm=="nabu") result=run(data,o,governor);
    else {
#ifndef NABU_CORE_ONLY
      lookup::official::Options cfg{o.seed,o.passes,o.cpu,o.check_only,o.mode,governor};
      lookup::official::Input input{data.name,data.source,data.sizes,data.sets,data.ends,data.count};
      if(o.algorithm=="ribbon")result=lookup::official::run_ribbon(input,cfg);
      else result=lookup::official::run_burr(input,cfg);
#else
      throw std::invalid_argument("baselines are disabled in this build");
#endif
    }
    std::cout<<"RESULT_JSON "<<result.dump()<<'\n';
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
