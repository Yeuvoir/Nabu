#include "ribbon.hpp"
#include "rocksdb/stop_watch.h"
#include "lsf/learned_static_function.hpp"
#include "lsf/model_freq.hpp"
#include "datasets/dataset.hpp"
#include "baselines/benchmark.hpp"
#include <iostream>
#include <sched.h>
#include <span>
#include <string>

using lookup::official::Input;
using lookup::official::json;
using lookup::official::Key;

namespace {

struct Labels {
  std::vector<std::uint16_t> labels;
  std::size_t classes;
  explicit Labels(const Input& d) : labels(d.count), classes(d.sets.size()) {
    for (std::size_t c = 0; c < d.sets.size(); ++c)
      for (Key k : d.sets[c]) labels[k] = std::uint16_t(c);
  }
  std::size_t size() const { return labels.size(); }
  std::size_t classes_count() const { return classes; }
  std::span<const float> get_example(std::size_t) const { return {}; }
  std::uint16_t get_label(std::size_t i) const { return labels[i]; }
  const std::vector<std::uint16_t>& get_labels() const { return labels; }
};

class CsfIndex {
  using Storage = lsf::FilteredLSFStorage<lsf::BitWiseFilterCoding<lsf::FilterHuffmanCoderCSF>>;
  lsf::ModelFreq model_;   
  lsf::LearnedStaticFunction<Labels, lsf::ModelFreq, Storage> lsf_;
public:
  explicit CsfIndex(const Labels& d) : model_(d.get_labels(), d.classes_count()), lsf_(d, model_) {}
  CsfIndex(const CsfIndex&) = delete;
  CsfIndex& operator=(const CsfIndex&) = delete;
  std::uint32_t lookup(Key key) { return std::uint32_t(lsf_.query(key, {})); }
  std::uint64_t table_bytes() const { return lsf_.storage_bytes(); }   
  std::uint64_t overflow_bytes() const { return 0; }
  std::uint64_t metadata_bytes() const { return sizeof(*this) + lsf_.model_bytes(); }   
};

struct Options { std::string dataset = "zipfian-5-12", mode = "mixed"; std::uint64_t seed = 1, passes = 1; unsigned cpu = 6; bool check_only = false; };
std::uint64_t number(const std::string& s) {
  if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) throw std::invalid_argument("expected unsigned integer: " + s);
  return std::stoull(s);
}
Options parse(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--check-only") { o.check_only = true; continue; }
    if (++i == argc) throw std::invalid_argument("missing value for " + a);
    const std::string v = argv[i];
    if (a == "--dataset") o.dataset = v;
    else if (a == "--mode") o.mode = v;
    else if (a == "--seed") o.seed = number(v);
    else if (a == "--passes") o.passes = number(v);
    else if (a == "--cpu") { const auto n = number(v); if (n >= CPU_SETSIZE) throw std::invalid_argument("CPU out of range"); o.cpu = unsigned(n); }
    else throw std::invalid_argument("unknown argument: " + a);
  }
  if (!o.passes || o.seed > UINT32_MAX || (o.mode != "mixed" && o.mode != "build") || (o.check_only && o.mode == "build"))
    throw std::invalid_argument("invalid workload settings");
  return o;
}
std::string pin_cpu(const Options& o) {   
  cpu_set_t allowed, single;
  CPU_ZERO(&allowed); CPU_ZERO(&single);
  if (sched_getaffinity(0, sizeof(allowed), &allowed) || !CPU_ISSET(o.cpu, &allowed)) throw std::runtime_error("requested CPU is not in process affinity");
  CPU_SET(o.cpu, &single);
  if (sched_setaffinity(0, sizeof(single), &single)) throw std::runtime_error("CPU pin failed");
  std::ifstream f("/sys/devices/system/cpu/cpu" + std::to_string(o.cpu) + "/cpufreq/scaling_governor");
  std::string governor = "unavailable"; f >> governor;
  if (!o.check_only && governor != "performance") throw std::runtime_error("performance governor required");
  return governor;
}
}

int main(int argc, char** argv) {
  try {
    const auto o = parse(argc, argv);
    const auto governor = pin_cpu(o);
    const lookup::Dataset data(o.dataset);
    if (data.sizes.size() > 65535) throw std::invalid_argument("lsf labels are 16-bit");
    const Input input{data.name, data.source, data.sizes, data.sets, data.ends, data.count};
    const lookup::official::Options cfg{o.seed, o.passes, o.cpu, o.check_only, o.mode, governor};
    json result = lookup::official::benchmark(input, cfg,
      {{"algorithm", "vl-burr"}, {"display_name", "VL-BuRR"},
       {"source", "gvinciguerra/LearnedStaticFunction: include/lsf (LearnedStaticFunction, ModelFreq, FilteredLSFStorage) + lib/burr-vl (VL-BuRR)"},
       {"configuration", "the artifact's ourCSF competitor (paper: Ours (CSF)): ModelFreq, FilteredLSFStorage<BitWiseFilterCoding<FilterHuffmanCoderCSF>>; "
                         "VL-BuRR RConfig<128,1,twobit,...,uint64_t>, kUseVLR, bucket 128, recursion depth 2, 0.96 slots per item, seed 42 (fixed in the artifact)"},
       {"hash", "XXH3-64 of the key (LearnedStaticFunction::hash), then VL-BuRR's own hashing"},
       {"model", "global class frequencies (ModelFreq), built inside the timed constructor"},
       {"adaptation", "keys 0..n-1 are the dataset indices the artifact hashes; lsf/model_wrapper.hpp (TFLite) stubbed; artifact console output during construction kept"}},
      [&] { const Labels labels(input); return CsfIndex(labels); });
    result["config"]["timed_region"] = "whole constructor: label array, class frequencies, filter and correction VL-BuRR builds "
                                       "(including the artifact's console output and temporary-buffer teardown); dataset generation and validation untimed";
    std::cout << "RESULT_JSON " << result.dump() << '\n';
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
