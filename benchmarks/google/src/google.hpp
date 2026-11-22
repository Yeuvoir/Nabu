#pragma once
#include "utils/hash.hpp"
#include "utils/json.hpp"
#include "benchmarks/google/measure.hpp"
#include "common.hpp"
#include <fstream>
#include <numeric>
#include <stdexcept>
#include <unistd.h>

namespace google_bench {
using Key = std::string_view;
using Sets = std::vector<std::vector<Key>>;
constexpr size_t kCount = 93395967;
inline const char* input_path() {
    const char* path = std::getenv("NABU_GOOGLE_KEYS");
    if (!path || !*path) throw std::invalid_argument("set NABU_GOOGLE_KEYS to the input key file");
    return path;
}
struct Arguments {
  uint64_t seed=1, passes=5;
  size_t limit=SIZE_MAX;
  bool check_only=false;
  std::string mode="mixed";
  Arguments(int argc,char** argv) {
    for(int i=1;i<argc;++i) {
      const std::string option=argv[i];
      if(option=="--check-only") {check_only=true;continue;}
      if(++i==argc)throw std::invalid_argument("missing argument");
      const std::string value=argv[i];
      if(option=="--seed")seed=std::stoull(value);
      else if(option=="--passes")passes=std::stoull(value);
      else if(option=="--limit")limit=std::stoull(value);
      else if(option=="--dataset" && value=="google-2gram-zipfian-32"){}
      else if(option=="--mode" && (value=="mixed" || value=="memory")){mode=value;}
      else if(option=="--threads" && value=="1"){}
      else if(option=="--load" && value=="0.95"){}
      else if(option=="--margin" && value=="4"){}
      else if(option=="--levels" && value=="4"){}
      else throw std::invalid_argument("unsupported argument: "+option+" "+value);
    }
    if(!passes || !limit)throw std::invalid_argument("empty measurement");
  }
};

struct Input {
  const char* file=nullptr;
  size_t file_bytes=0;
  std::vector<Key> keys;
  Sets sets;
  std::vector<uint8_t> labels;
  std::mt19937_64 rng;
  explicit Input(const Arguments& args):rng(args.seed ^ UINT64_C(0x9e3779b97f4a7c15)) {
    const int fd=open(input_path(),O_RDONLY);
    struct stat st{};
    if(fd<0 || fstat(fd,&st))throw std::runtime_error("cannot open Google corpus");
    file_bytes=st.st_size;
    file=static_cast<const char*>(mmap(nullptr,file_bytes,PROT_READ,MAP_PRIVATE,fd,0));
    close(fd);
    if(file==MAP_FAILED)throw std::runtime_error("mmap failed");
    keys.reserve(std::min(args.limit,kCount));
    for(const char* begin=file;begin<file+file_bytes && keys.size()<args.limit;) {
      const char* nl=static_cast<const char*>(std::memchr(begin,'\n',file+file_bytes-begin));
      const char* end=nl?nl:file+file_bytes;
      const char* trimmed=end>begin && end[-1]=='\r'?end-1:end;
      keys.emplace_back(begin,size_t(trimmed-begin));
      begin=end+1;
    }
    if(args.limit==SIZE_MAX && keys.size()!=kCount)throw std::runtime_error("unexpected corpus size");
    std::vector<uint32_t> permutation(keys.size());
    std::iota(permutation.begin(),permutation.end(),0);
    std::shuffle(permutation.begin(),permutation.end(),rng);
    sets.resize(32);labels.resize(keys.size());
    const auto counts=zipf_profile::sizes(keys.size());
    size_t at=0;
    for(size_t c=0;c<32;++c) {
      sets[c].reserve(counts[c]);
      for(uint64_t j=0;j<counts[c];++j) {
        const auto position=permutation[at++];labels[position]=uint8_t(c);
        sets[c].push_back(keys[position]);
      }
    }
  }
  ~Input(){if(file && file!=MAP_FAILED)munmap(const_cast<char*>(file),file_bytes);}
};

struct Queries {
  std::string buffer;
  std::vector<Key> keys;
  uint64_t expected=0,fingerprint=0;
  explicit Queries(Input& input) {
    std::vector<uint32_t> picks(input.keys.size());
    uint64_t bytes=0;
    for(auto& p:picks) {
      p=uint32_t(input.rng()%input.keys.size());
      expected+=input.labels[p];bytes+=input.keys[p].size();
      fingerprint=lookup::mix64(fingerprint^p);
    }
    buffer.reserve(bytes);keys.reserve(picks.size());
    for(auto p:picks) {
      const size_t offset=buffer.size();buffer.append(input.keys[p]);
      keys.emplace_back(buffer.data()+offset,input.keys[p].size());
    }
  }
};
inline uint64_t rss_kb(const char* field) {
  std::ifstream file("/proc/self/status");std::string key,rest;
  while(file>>key) {
    if(key==std::string(field)+":") {uint64_t value;file>>value;return value;}
    std::getline(file,rest);
  }
  throw std::runtime_error("missing RSS field");
}
}
