#include "src/construct/Construct.h"
#include "src/construct/Csf.h"
#include "src/construct/filter/AutoFilterSelection.h"
#include "datasets/dataset.hpp"
#include "baselines/benchmark.hpp"
#include <cstring>
#include <fstream>
#include <iostream>
#include <sched.h>
#include <string>
#include <unordered_map>

using lookup::official::Input;
using lookup::official::json;
using lookup::official::Key;

namespace {
struct Decision {
  double alpha = 0, n_over_N = 0, lower_bound = 0;
  int bits_per_element = 0, num_hashes = 0;   
};

Decision decide(const std::vector<std::uint32_t>& values) {
  std::unordered_map<std::uint32_t, std::uint64_t> frequency;
  for (auto v : values) ++frequency[v];
  std::uint64_t highest = 0;
  for (const auto& [value, count] : frequency) highest = std::max(highest, count);
  Decision d;
  d.alpha = double(highest) / double(values.size());
  d.n_over_N = double(frequency.size()) / double(values.size());
  const auto best = caramel::bestDiscreteBloomAllK(d.alpha, d.n_over_N);
  d.lower_bound = best.lb;
  if (best.lb > 0) {
    d.bits_per_element = best.bpe;
    d.num_hashes = best.k;
  }
  return d;
}

class AutoCsfIndex {
  caramel::CsfPtr<std::uint32_t> csf_;
  Decision decision_;
  std::uint64_t buckets_ = 0;
public:
  explicit AutoCsfIndex(const Input& d) {
    std::vector<std::string> keys;
    std::vector<std::uint32_t> values;
    keys.reserve(d.count);
    values.reserve(d.count);
    for (std::uint32_t c = 0; c < d.sets.size(); ++c)
      for (Key k : d.sets[c]) {
        keys.emplace_back(reinterpret_cast<const char*>(&k), sizeof k);
        values.push_back(c);
      }
    decision_ = decide(values);
    caramel::PreFilterConfigPtr filter = nullptr;
    if (decision_.bits_per_element)
      filter = std::make_shared<caramel::BloomPreFilterConfig>(decision_.bits_per_element, decision_.num_hashes);
    csf_ = caramel::constructCsf<std::uint32_t>(keys, values, filter,  false);
    buckets_ = csf_->getStats().bucket_stats.num_buckets;
  }
  std::uint32_t lookup(Key key) const { return csf_->query(reinterpret_cast<const char*>(&key), sizeof key); }

  std::uint64_t table_bytes() const {
    const auto s = csf_->getStats();
    return std::uint64_t(s.solution_bytes + s.filter_bytes);
  }
  std::uint64_t overflow_bytes() const { return buckets_ * (sizeof(std::uint32_t) + 13); }
  std::uint64_t metadata_bytes() const {   
    return std::uint64_t(csf_->getStats().metadata_bytes) - overflow_bytes() + sizeof(*this);
  }
  const Decision& decision() const { return decision_; }
  std::uint64_t buckets() const { return buckets_; }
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
    const Input input{data.name, data.source, data.sizes, data.sets, data.ends, data.count};
    const lookup::official::Options cfg{o.seed, o.passes, o.cpu, o.check_only, o.mode, governor};
    Decision decision;
    std::uint64_t buckets = 0;
    json result = lookup::official::benchmark(input, cfg,
      {{"algorithm", "autocsf"}, {"display_name", "AutoCSF"},
       {"source", "detorresramos/AutoCSF-Benchmarks: methods/decision_rules.py (AutoCSF rule, Bloom) + deps/CaramelDB (CSF, Bloom prefilter)"},
       {"configuration", "CSFFilter(\"bloom\", \"optimal\") of the artifact's synthetic comparison: CaramelDB constructCsf<uint32_t> "
                         "(3-hash equations, DELTA 1.089, ~3500 equations per bucket, canonical Huffman codes) with the Bloom prefilter "
                         "chosen by bestDiscreteBloomAllK (bits per element 1..8, hashes 1..8) when its lower bound is positive"},
       {"hash", "SpookyHash128 of the 8 key bytes (CaramelDB hashKey); the Bloom prefilter's own hashing"},
       {"threads", 1},
       {"adaptation", "64-bit keys as 8-byte strings (CaramelDB's key type), class labels as uint32_t values; compiled without OpenMP (single-threaded build)"}},
      [&] {
        AutoCsfIndex index(input);
        decision = index.decision();
        buckets = index.buckets();
        return index;
      });
    result["config"]["timed_region"] = "whole constructor: key strings and value array, the AutoCSF decision (value frequencies), "
                                       "the Bloom prefilter when chosen, CaramelDB construction and temporary-buffer teardown; "
                                       "dataset generation and validation untimed";
    result["config"]["autocsf_decision"] = {{"alpha", decision.alpha}, {"n_over_N", decision.n_over_N}, {"lower_bound", decision.lower_bound},
                                            {"filter", decision.bits_per_element ? "bloom" : "none"},
                                            {"bloom_bits_per_element", decision.bits_per_element}, {"bloom_num_hashes", decision.num_hashes}};
    result["metric"]["buckets"] = {buckets};
    std::cout << "RESULT_JSON " << result.dump() << '\n';
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
