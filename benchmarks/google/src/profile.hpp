#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <vector>
namespace zipf_profile {
inline std::vector<uint64_t> sizes(uint64_t n) {
  const std::array<uint64_t,32> weights={164464,173388,181216,191136,198360,211624,222816,237388,254568,270104,285384,308648,331724,360264,387892,421952,463628,513096,564920,631876,712184,813760,937460,1097724,1312324,1605236,2020076,2653280,3708560,5706888,10496744,29670180};
  const uint64_t total=67108864;
  std::vector<uint64_t> counts(32),remainders(32);
  std::array<unsigned,32> order;
  uint64_t assigned=0;
  for(unsigned c=0;c<32;++c){counts[c]=n*weights[c]/total;remainders[c]=n*weights[c]%total;assigned+=counts[c];order[c]=c;}
  std::stable_sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return remainders[a]>remainders[b];});
  for(uint64_t i=0;i<n-assigned;++i)++counts[order[i]];
  return counts;
}
}
