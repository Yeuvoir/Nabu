 
#pragma once
#include "profile.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <random>
#include <stdexcept>
#include <sched.h>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <vector>

namespace bb {
struct Input {
  std::vector<std::vector<std::string_view>> sets;
  std::uint64_t count = 0;
};

inline Input load(unsigned classes, std::uint64_t seed, std::size_t limit) {
  const char* path = std::getenv("NABU_GOOGLE_KEYS");
  if(!path || !*path)throw std::invalid_argument("set NABU_GOOGLE_KEYS to the input key file");
  const int fd = ::open(path, O_RDONLY);
  struct stat st{};
  if (fd < 0 || fstat(fd, &st) != 0) { std::perror(path); std::exit(1); }
  const char* file = static_cast<const char*>(mmap(nullptr, std::size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0));
  std::vector<std::string_view> keys;
  for (const char* b = file; b < file + st.st_size && keys.size() < limit;) {
    const char* nl = static_cast<const char*>(std::memchr(b, '\n', std::size_t(file + st.st_size - b)));
    const char* e = nl ? nl : file + st.st_size;
    const char* end = (e > b && e[-1] == '\r') ? e - 1 : e;
    keys.emplace_back(b, std::size_t(end - b));
    b = e + 1;
  }
  std::mt19937_64 rng(seed ^ UINT64_C(0x9e3779b97f4a7c15));
  std::vector<std::uint32_t> perm(keys.size());
  for (std::size_t i = 0; i < keys.size(); ++i) perm[i] = std::uint32_t(i);
  std::shuffle(perm.begin(), perm.end(), rng);
  Input in;
  in.sets.resize(classes);
  if(classes!=32)throw std::runtime_error("Zipfian Google requires 32 classes");
  const auto counts=zipf_profile::sizes(keys.size());
  size_t at=0;
  for(size_t c=0;c<32;++c)for(uint64_t j=0;j<counts[c];++j)in.sets[c].push_back(keys[perm[at++]]);
  in.count = keys.size();
  return in;
}

inline void pin(int cpu) {
  cpu_set_t set; CPU_ZERO(&set); CPU_SET(cpu, &set);
  if (sched_setaffinity(0, sizeof set, &set) != 0) { std::perror("sched_setaffinity"); std::exit(1); }
}

template <class Make, class Bytes>
void run(const char* method, const Input& in, Make&& make, Bytes&& bytes) {
  const auto t0 = std::chrono::steady_clock::now();
  const auto index = make();
  const double build_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::uint64_t errors = 0;
  for (std::uint32_t c = 0; c < in.sets.size(); ++c)
    for (std::string_view k : in.sets[c]) errors += index->lookup(k) != c;
  if (errors) { std::fprintf(stderr, "%s: %llu classification errors\n", method, (unsigned long long)errors); std::exit(1); }
  std::printf("RESULT_JSON {\"method\":\"%s\",\"keys\":%llu,\"classes\":%zu,\"build_s\":%.3f,\"bits_per_key\":%.4f}\n", method,
              (unsigned long long)in.count, in.sets.size(), build_s, 8.0 * double(bytes(*index)) / double(in.count));
  std::fflush(stdout);
}
}   
