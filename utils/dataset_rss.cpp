 

#include "datasets/dataset.hpp"
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

int main(int argc, char** argv) {
  try {
    if (argc != 2) throw std::invalid_argument("usage: dataset_rss DATASET");
    const lookup::Dataset data(argv[1]);
    std::uint64_t sum = 0;
    for (const auto& set : data.sets)
      for (lookup::Key key : set) sum += key;
    std::printf("RESULT_JSON {\"dataset\":\"%s\",\"key_count\":%llu,\"classes\":%zu,\"key_sum\":%llu}\n", data.name.c_str(),
                (unsigned long long)data.count, data.sizes.size(), (unsigned long long)sum);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
}
