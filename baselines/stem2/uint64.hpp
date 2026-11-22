#pragma once
#include "candidates/stem2/STEM/STEM_data.h"
#include "datasets/dataset.hpp"
#include "utils/build_timer.hpp"
#include <memory>
#include <numeric>

namespace lookup {
using NativeControl=STEM_Control<uint64_t,uint32_t>;
using NativeData=STEM_Data<uint64_t,uint32_t>;

inline std::unique_ptr<NativeControl> partition_control(Sets& sets, uint64_t seed) {
  InputBase::setSeed(static_cast<uint32_t>(seed));
  std::srand(static_cast<unsigned>(seed));
  std::vector<int> labels(sets.size());
  std::iota(labels.begin(),labels.end(),0);
  auto c=std::make_unique<NativeControl>(sets.size(),sets,labels);
  c->treeRoot=c->buildPartitionTree(sets,labels);
  return c;
}

inline Partition extract_partition(NativeControl& c) {
  std::vector<std::shared_ptr<PartitionTreeNode>> stack{c.treeRoot}, nodes;
  while (!stack.empty()) {
    auto node=stack.back(); stack.pop_back();
    if (node->isLeaf) { node->indices=node->index.at(0); continue; }
    node->indices=nodes.size(); nodes.push_back(node);
    stack.push_back(node->left); stack.push_back(node->right);
  }
  Partition result;
  for (const auto& n: nodes) {
    auto code=[&](const auto& child) { return child->indices+(child->isLeaf ? int(nodes.size()) : 0); };
    result.branches.push_back({code(n->left),code(n->right),n->left->index,n->right->index});
  }
  return result;
}

inline void build_checked(NativeControl& c, Sets& sets, const Partition& expected) {
  c.buildSTEM(sets); c.createMap();
  if (c.totalXBSS != static_cast<int>(expected.branches.size()))
    throw std::runtime_error("STEM2 tree size mismatch");
  for (size_t i=0; i<expected.branches.size(); ++i)
    if (c.nextIndexTrue[i]!=expected.branches[i].yes || c.nextIndexFalse[i]!=expected.branches[i].no)
      throw std::runtime_error("STEM2 partition routing mismatch");
}

class Stem2 {
 public:
  Stem2(NativeControl& c, Sets& sets, const Partition& expected, BuildTimer* timer=nullptr) {
    build_checked(c,sets,expected);
    if (timer) timer->lap("control");
    data_=std::make_unique<NativeData>(c); data_->buildDataPlane();
    if (timer) timer->lap("export");
  }
  inline uint32_t lookup(uint64_t key) { return data_->query(key); }
  uint64_t table_bytes() const {
    uint64_t bytes=0;
    for (const auto& n:data_->dataXBSS_Set)
      bytes += (n.cbf_data.bloom->capacity()+7)/8+n.othello.mem.capacity()*sizeof(uint64_t);
    return bytes;
  }
  uint64_t overflow_bytes() const { return 0; }

  uint64_t metadata_bytes() const {
    uint64_t bytes=sizeof(*this)+sizeof(NativeData)+
      data_->dataXBSS_Set.capacity()*sizeof(XBSS_data<uint64_t,uint32_t>)+
      (data_->nextIndexTrue.capacity()+data_->nextIndexFalse.capacity())*sizeof(int);
    for (const auto& n:data_->dataXBSS_Set) bytes+=sizeof(*n.cbf_data.bloom);
    return bytes;
  }
 private:
  std::unique_ptr<NativeData> data_;
};

}
