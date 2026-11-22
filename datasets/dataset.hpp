#pragma once
#include "stem2_sizes.hpp"
#include "small_sizes.hpp"
#include <algorithm>
#include <map>
#include <numeric>
#include <stdexcept>
#include <string>

namespace lookup {
using Key = uint64_t;
using Sets = std::vector<std::vector<Key>>;
using KeyLabels = std::vector<std::pair<Key, uint32_t>>;   

inline const std::map<std::string, std::vector<uint64_t>>& class_profiles() {
  static const std::map<std::string, std::vector<uint64_t>> all = {
#define ENTRY(d,s,n) {#d "-" #s "-" #n, d##_##s##_##n}
    ENTRY(zipfian,5,12), ENTRY(zipfian,5,14), ENTRY(zipfian,5,16),
    ENTRY(zipfian,5,18), ENTRY(zipfian,5,20), ENTRY(zipfian,5,22),
    ENTRY(normal,5,12), ENTRY(normal,5,14), ENTRY(normal,5,16),
    ENTRY(normal,5,18), ENTRY(normal,5,20), ENTRY(normal,5,22),
    ENTRY(uniform,5,12), ENTRY(uniform,5,14), ENTRY(uniform,5,16),
    ENTRY(uniform,5,18), ENTRY(uniform,5,20), ENTRY(uniform,5,22),
    ENTRY(zipfian,1,24), ENTRY(zipfian,2,24),
    ENTRY(zipfian,3,24), ENTRY(zipfian,4,24), ENTRY(zipfian,5,24),
    ENTRY(zipfian,6,24), ENTRY(zipfian,7,24), ENTRY(zipfian,8,24), ENTRY(zipfian,9,24),
    ENTRY(normal,1,24), ENTRY(normal,2,24),
    ENTRY(normal,3,24), ENTRY(normal,4,24), ENTRY(normal,5,24),
    ENTRY(normal,6,24), ENTRY(normal,7,24), ENTRY(normal,8,24), ENTRY(normal,9,24),
    ENTRY(uniform,1,24), ENTRY(uniform,2,24),
    ENTRY(uniform,3,24), ENTRY(uniform,4,24), ENTRY(uniform,5,24),
    ENTRY(uniform,6,24), ENTRY(uniform,7,24), ENTRY(uniform,8,24), ENTRY(uniform,9,24),
     
    ENTRY(zipfian,3,20), ENTRY(zipfian,4,20), ENTRY(zipfian,6,20), ENTRY(zipfian,7,20),
    ENTRY(zipfian,8,20), ENTRY(zipfian,9,20),
    ENTRY(uniform,3,20), ENTRY(uniform,4,20), ENTRY(uniform,6,20), ENTRY(uniform,7,20),
    ENTRY(uniform,8,20), ENTRY(uniform,9,20)
#undef ENTRY
  };
  return all;
}

struct Dataset {
  std::string name, source;
  std::vector<uint64_t> sizes, ends;
  Sets sets;
  uint64_t count = 0;
  explicit Dataset(const std::string& requested) : name(requested) {
    auto found = class_profiles().find(name);
    if (found != class_profiles().end()) {
      sizes = found->second;
      source = "fixed-class-profile";
    } else if (name.size() >= 3 && (name.substr(name.size()-3) == "-26" || name.substr(name.size()-3) == "-28")) {

      const auto from = name.substr(0, name.size()-2) + "24";
      auto it = class_profiles().find(from);
      if (it == class_profiles().end()) throw std::invalid_argument("unknown dataset: " + name);
      const uint64_t factor = name.substr(name.size()-2) == "26" ? 4 : 16;
      source = "scaled:" + from + "*" + std::to_string(factor);
      for (uint64_t size : it->second) sizes.push_back(size * factor);
    } else {

      if (name.size() < 3 || name.substr(name.size()-3) != "-22")
        throw std::invalid_argument("unknown dataset: " + name);
      const auto from = name.substr(0, name.size()-2) + "24";
      auto it = class_profiles().find(from);
      if (it == class_profiles().end()) throw std::invalid_argument("unknown dataset: " + name);
      source = "scaled-largest-remainder:" + from + "/4";
      const auto& raw = it->second;
      sizes.resize(raw.size());
      for (size_t i=0; i<raw.size(); ++i) sizes[i] = raw[i]/4;
      const uint64_t target = (std::accumulate(raw.begin(), raw.end(), uint64_t{0}) + 2)/4;
      auto extra = target - std::accumulate(sizes.begin(), sizes.end(), uint64_t{0});
      std::vector<size_t> order(raw.size());
      std::iota(order.begin(), order.end(), 0);
      std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return raw[a]%4 > raw[b]%4; });
      for (size_t i=0; i<extra; ++i) ++sizes[order[i]];
    }
    fill();
  }
   
  Dataset(std::string dataset_name, std::vector<uint64_t> class_sizes)
      : name(std::move(dataset_name)), source("explicit-sizes"), sizes(std::move(class_sizes)) { fill(); }

 private:
  void fill() {
    sets.resize(sizes.size());
    for (size_t i=0; i<sizes.size(); ++i) {
      if (!sizes[i]) throw std::invalid_argument("empty class in author dataset");
      sets[i].resize(sizes[i]);
      std::iota(sets[i].begin(), sets[i].end(), count);
      count += sizes[i];
      ends.push_back(count);
    }
  }

 public:
  uint32_t label(Key k) const {
    if (k >= count) throw std::out_of_range("unknown key has no exact label");
    return std::upper_bound(ends.begin(), ends.end(), k) - ends.begin();
  }
};
struct Branch {
  int yes = 0, no = 0;
  std::vector<int> small, large;
};
struct Partition { std::vector<Branch> branches; };
inline std::vector<Key> gather(const Sets& sets, const std::vector<int>& labels) {
  std::vector<Key> keys;
  size_t n=0;
  for (int label: labels) n += sets.at(label).size();
  keys.reserve(n);
  for (int label: labels) keys.insert(keys.end(), sets[label].begin(), sets[label].end());
  return keys;
}
}
