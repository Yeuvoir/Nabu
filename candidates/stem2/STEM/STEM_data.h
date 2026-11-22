
#include "XBSS_control.h"
#include "XBSS_data.h"
#include "STEM_control.h"
#include <algorithm>
#include <cstdint>
#include <vector>

template <class K, class V> class STEM_Data {

public:

  vector<XBSS_control<K, V>> controlXBSS_Set;
  vector<XBSS_data<K, V>> dataXBSS_Set;
  int num_set;
  int totalSize = 0;
  shared_ptr<PartitionTreeNode> treeRoot;
  vector<int> nextIndexTrue;
  vector<int> nextIndexFalse;
  int totalXBSS = 0;
  uint8_t *newMemoryBlock;

  uint64_t seed1;
  uint64_t seed2;

  Hasher64<K> hashA;
  Hasher64<K> hashB;

public:
  explicit STEM_Data(STEM_Control<K, V> &stem_control) {
    this->controlXBSS_Set = stem_control.controlXBSS_Set;
    this->num_set = stem_control.num_set;
    totalSize = 0;
    nextIndexFalse = stem_control.nextIndexFalse;
    nextIndexTrue = stem_control.nextIndexTrue;
    totalXBSS = stem_control.totalXBSS;
    treeRoot = stem_control.treeRoot;

    seed1 = stem_control.seed1;
    seed2 = stem_control.seed2;
    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);
  }

  void buildDataPlane() {

    dataXBSS_Set.clear();
    int k = 0;
    for (XBSS_control<K, V> &controlXBSS : controlXBSS_Set) {
      XBSS_data<K, V> xbss_data;
      xbss_data.install(controlXBSS);
      dataXBSS_Set.push_back(xbss_data);
      k++;
    }
  }

  inline int query(K key) {
    int index = 0;

    shared_ptr<PartitionTreeNode> node = treeRoot;

    uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
    uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

    while (index < totalXBSS) {
      if (dataXBSS_Set[index].query(key, hashval1, hashval2)) {
        index = nextIndexTrue[index];
      } else {
        index = nextIndexFalse[index];
      }
    }
    return index - totalXBSS;
  }

  ~STEM_Data() {}
};
