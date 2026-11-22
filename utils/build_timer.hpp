#pragma once
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lookup {

struct BuildTimer {
  using Clock=std::chrono::steady_clock;
  std::vector<std::pair<std::string,uint64_t>> phases;
  Clock::time_point last=Clock::now();
  void restart() { last=Clock::now(); }
  void lap(const char* name) {
    const auto now=Clock::now();
    phases.emplace_back(name,std::chrono::duration_cast<std::chrono::nanoseconds>(now-last).count());
    last=now;
  }
  uint64_t total() const {
    uint64_t ns=0;
    for (const auto& p:phases) ns+=p.second;
    return ns;
  }
};
}
