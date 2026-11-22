
#ifndef XBSS_CONTROL_H
#define XBSS_CONTROL_H
#include "../utils/common.h"
#include "control_plane_othello.h"
#include "countingBloomFilter_control.h"
#include "data_plane_othello.h"
#include <cstdint>
#include <functional>
#include <iostream>
#include <unordered_set>
#include <utility>
#include <vector>
using namespace std;

template <typename K, class V> class XBSS_control {
public:
  ControlPlaneOthello<K, V, 1, 0> othello;
  CountingBloomFilter_control<K> cbf;

  uint32_t n_positive_keys;
  uint32_t n_negative_keys;
  float key_ratio;
  uint64_t startIndex;

  float o_ratio = 1;
  float load_factor = 0.95;

  uint64_t seed1;
  uint64_t seed2;

  Hasher64<K> hashA;
  Hasher64<K> hashB;

  std::unique_ptr<std::vector<K>[]> TNK_table;
  std::unique_ptr<std::vector<K>[]> FPK_table;

  unordered_set<K> PK; /*positive key set*/
  unordered_set<K> NK; /*negative key set*/
  unordered_set<K> FPK;
  unordered_set<K> update_FPK;
  unordered_set<K> update_TPK;
  unordered_set<K> update_TNK;

  XBSS_control() {}

  XBSS_control(const XBSS_control &obj) {
    n_positive_keys = obj.n_positive_keys;
    n_negative_keys = obj.n_negative_keys;
    cbf = obj.cbf;
    othello = obj.othello;
    key_ratio = obj.key_ratio;
    startIndex = obj.startIndex;
    o_ratio = obj.o_ratio;
    load_factor = obj.load_factor;
    seed1 = obj.seed1;
    seed2 = obj.seed2;
    hashA = obj.hashA;
    hashB = obj.hashB;
    PK = obj.PK;
    NK = obj.NK;
    FPK = obj.FPK;
    update_FPK = obj.update_FPK;
    update_TPK = obj.update_TPK;
    update_TNK = obj.update_TNK;

    if (obj.TNK_table && obj.cbf.m_width > 0) {
      TNK_table = std::make_unique<std::vector<K>[]>(obj.cbf.m_width);
      for (int i = 0; i < obj.cbf.m_width; ++i)
        TNK_table[i] = obj.TNK_table[i];
    }

    if (obj.FPK_table && obj.cbf.m_width > 0) {
      FPK_table = std::make_unique<std::vector<K>[]>(obj.cbf.m_width);
      for (int i = 0; i < obj.cbf.m_width; ++i)
        FPK_table[i] = obj.FPK_table[i];
    }
  }

  XBSS_control &operator=(const XBSS_control &obj) {
    if (this == &obj)
      return *this;

    n_positive_keys = obj.n_positive_keys;
    n_negative_keys = obj.n_negative_keys;
    cbf = obj.cbf;
    othello = obj.othello;
    key_ratio = obj.key_ratio;
    startIndex = obj.startIndex;
    o_ratio = obj.o_ratio;
    load_factor = obj.load_factor;
    seed1 = obj.seed1;
    seed2 = obj.seed2;
    hashA = obj.hashA;
    hashB = obj.hashB;
    PK = obj.PK;
    NK = obj.NK;
    FPK = obj.FPK;
    update_FPK = obj.update_FPK;
    update_TPK = obj.update_TPK;
    update_TNK = obj.update_TNK;

    TNK_table.reset();
    FPK_table.reset();

    if (obj.TNK_table && obj.cbf.m_width > 0) {
      TNK_table = std::make_unique<std::vector<K>[]>(obj.cbf.m_width);
      for (int i = 0; i < obj.cbf.m_width; ++i)
        TNK_table[i] = obj.TNK_table[i];
    }

    if (obj.FPK_table && obj.cbf.m_width > 0) {
      FPK_table = std::make_unique<std::vector<K>[]>(obj.cbf.m_width);
      for (int i = 0; i < obj.cbf.m_width; ++i)
        FPK_table[i] = obj.FPK_table[i];
    }

    return *this;
  }

  void init(uint32_t n_positive_keys, uint32_t n_negative_keys,
            uint64_t &startIndex, float load_factor = 0.95,
            float othello_ratio = 1) {
    this->o_ratio = othello_ratio;
    this->n_positive_keys = n_positive_keys;
    this->n_negative_keys = n_negative_keys;
    this->key_ratio = this->n_negative_keys / (float)this->n_positive_keys;

    cbf.init(n_positive_keys, 4, startIndex, 0.893 / key_ratio);

    seed1 = uint64_t(InputBase::rand());
    seed2 = uint64_t(InputBase::rand());

    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);

    TNK_table = std::make_unique<std::vector<K>[]>(cbf.m_width);
    FPK_table = std::make_unique<std::vector<K>[]>(cbf.m_width);
  }

  void init(uint32_t n_positive_keys, uint32_t n_negative_keys, uint64_t seed1,
            uint64_t seed2, uint64_t &startIndex, float load_factor = 0.95,
            float othello_ratio = 1) {
    this->o_ratio = othello_ratio;
    this->n_positive_keys = n_positive_keys;
    this->n_negative_keys = n_negative_keys;
    this->key_ratio = this->n_negative_keys / (float)this->n_positive_keys;
    this->seed1 = seed1;
    this->seed2 = seed2;

    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);

    cbf.init(n_positive_keys, 4, startIndex, 0.893 / key_ratio);

    TNK_table = std::make_unique<std::vector<K>[]>(cbf.m_width);
    FPK_table = std::make_unique<std::vector<K>[]>(cbf.m_width);
  }

  bool check(const vector<K> &positive_keys, const vector<K> &negative_keys) {
    bool vf_query;
    V v;
    for (uint64_t key : positive_keys) {

      uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

      if (cbf.Count(key, hashval1, hashval2)) {
        vf_query = true;
      } else {
        vf_query = false;
      }

      if (vf_query) {

        othello.query(key, v, hashval1, hashval2);
      } else {
        v = 0;
      }
      if (v == 0) {
        cout << "``````````check fail`````````` " << key << endl;
        return false;
      }
    }

    for (uint64_t key : negative_keys) {

      uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

      if (cbf.Count(key, hashval1, hashval2)) {
        vf_query = true;
      } else {
        vf_query = false;
      }

      if (vf_query) {
        othello.query(key, v, hashval1, hashval2);
      } else {
        v = 0;
      }
      if (v != 0) {
        cout << "``````````check fail`````````` " << key << endl;
        return false;
      }
    }
    return true;
  }

  // Inserts keys in XBSS in batch
  bool batch_insert_XBSS(const vector<K> &positive_keys,
                         const vector<K> &negative_keys, uint64_t &startIndex) {
    if (this->n_positive_keys != positive_keys.size() ||
        this->n_negative_keys != negative_keys.size()) {
      cout << "Key error, insertion failed" << endl;
      return true;
    }

    PK.clear();
    NK.clear();
    FPK.clear();

    if (FPK_table) {
      for (int i = 0; i < cbf.m_width; i++) {
        FPK_table[i].clear();
        FPK_table[i].shrink_to_fit();
      }
    }

    if (TNK_table) {
      for (int i = 0; i < cbf.m_width; i++) {
        TNK_table[i].clear();
        TNK_table[i].shrink_to_fit();
      }
    }

    for (uint64_t key : positive_keys) {

      uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

      cbf.Insert(key, hashval1, hashval2);
      PK.insert(key);
    }
    vector<K> FPK_vector; /*false positive key set*/
    FPK_vector.clear();
    for (uint64_t key : negative_keys) {

      uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

      if (cbf.Count(key, hashval1, hashval2) != 0) {
        FPK_vector.push_back(key);
        FPK.insert(key);
        vector<uint64_t> indexes = cbf.returnIndex(key, hashval1, hashval2);
        for (uint64_t index : indexes) {
          FPK_table[index].push_back(key);
        }
      } else {
        vector<uint64_t> indexes = cbf.returnIndex(key, hashval1, hashval2);
        for (uint64_t index : indexes) {
          TNK_table[index].push_back(key);
        }
      }
      NK.insert(key);
    }
    // cout << "When build othello, startIndex is: " << startIndex << endl;

    othello = ControlPlaneOthello<K, V, 1, 0>(
        startIndex, startIndex + 1, seed1, seed2,
        this->n_positive_keys + FPK_vector.size(), this->o_ratio);
    startIndex += 2;
    // cout << "false positive size: " << FPK_vector.size() << endl;

    for (uint64_t key : positive_keys) {

      uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

      if (!othello.insert(pair<K, V>(key, 1), hashval1, hashval2)) {
        startIndex -= cbf.m_num_hashes;
        startIndex -= 2;
        startIndex++;
        cbf.init(n_positive_keys, 4, startIndex, 0.893 / key_ratio);
        return batch_insert_XBSS(positive_keys, negative_keys, startIndex);
      }
    }

    for (int i = 0; i < FPK_vector.size(); i++) {

      uint32_t hashval1 = hashA(FPK_vector[i]) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(FPK_vector[i]) & 0xFFFFFFFF;

      if (!othello.insert(pair<K, V>(FPK_vector[i], 0), hashval1, hashval2)) {
        startIndex -= cbf.m_num_hashes;
        startIndex -= 2;
        startIndex++;
        cbf.init(n_positive_keys, 4, startIndex, 0.893 / key_ratio);
        return batch_insert_XBSS(positive_keys, negative_keys, startIndex);
      }
    }
    cbf.transferBloom();
    return true;
  }

  void batch_insert_BF(vector<pair<K, V>> toInsert) {
    update_FPK.clear();
    update_TPK.clear();
    update_TNK.clear();
    for (const auto &kv : toInsert) {
      if (kv.second == 1) {

        uint32_t hashval1 = hashA(kv.first) & 0xFFFFFFFF;
        uint32_t hashval2 = hashB(kv.first) & 0xFFFFFFFF;

        PK.insert(kv.first);
        cbf.Insert(kv.first, hashval1, hashval2);
        vector<uint64_t> indexes =
            cbf.returnIndex(kv.first, hashval1, hashval2);
        for (uint64_t index : indexes) {
          auto it = TNK_table[index].begin();
          // Check whether the elements stored at positions pos1 and pos2 in the
          // true negative table have become false positives.
          while (it != TNK_table[index].end()) {

            uint32_t hashval1x = hashA(*it) & 0xFFFFFFFF;
            uint32_t hashval2x = hashB(*it) & 0xFFFFFFFF;

            if (cbf.Count(*it, hashval1x, hashval2x) != 0) {
              FPK.insert(*it);
              update_FPK.insert(*it);
              FPK_table[index].push_back(*it);
              it = TNK_table[index].erase(it);
            } else {
              ++it;
            }
          }
        }
        update_TPK.insert(kv.first);
      }
    }

    for (const auto &kv : toInsert) {
      if (kv.second == 0) {

        uint32_t hashval1 = hashA(kv.first) & 0xFFFFFFFF;
        uint32_t hashval2 = hashB(kv.first) & 0xFFFFFFFF;

        if (cbf.Count(kv.first, hashval1, hashval2) != 0) {
          FPK.insert(kv.first);
          update_FPK.insert(kv.first);
          vector<uint64_t> indexes =
              cbf.returnIndex(kv.first, hashval1, hashval2);
          for (uint64_t index : indexes) {
            FPK_table[index].push_back(kv.first);
          }
        } else {
          vector<uint64_t> indexes =
              cbf.returnIndex(kv.first, hashval1, hashval2);
          for (uint64_t index : indexes) {
            TNK_table[index].push_back(kv.first);
          }
        }
        NK.insert(kv.first);
      }
    }
    cbf.transferBloom();
  }

  void batch_delete_BF(vector<pair<K, int>> toRemove) {
    update_FPK.clear();
    // update_TNK.clear();
    update_TPK.clear();

    for (const auto &key : toRemove) {
      if (key.second == 1) {

        uint32_t hashval1 = hashA(key.first) & 0xFFFFFFFF;
        uint32_t hashval2 = hashB(key.first) & 0xFFFFFFFF;

        cbf.Remove(key.first, hashval1, hashval2);
        PK.erase(key.first);
        update_TPK.insert(key.first);

        vector<uint64_t> indexes =
            cbf.returnIndex(key.first, hashval1, hashval2);

        for (uint64_t index : indexes) {
          auto it = FPK_table[index].begin();
          while (it != FPK_table[index].end()) {

            uint32_t hashval1x = hashA(*it) & 0xFFFFFFFF;
            uint32_t hashval2x = hashB(*it) & 0xFFFFFFFF;

             
            if (cbf.Count(*it, hashval1x, hashval2x) == 0) {
              FPK.erase(*it);
               
              update_FPK.insert(*it);
              TNK_table[index].push_back(*it);
              it = FPK_table[index].erase(it);
            } else {
              ++it;
            }
          }
        }
      } else {
        NK.erase(key.first);

        uint32_t hashval1 = hashA(key.first) & 0xFFFFFFFF;
        uint32_t hashval2 = hashB(key.first) & 0xFFFFFFFF;

        vector<uint64_t> indexes =
            cbf.returnIndex(key.first, hashval1, hashval2);
        for (uint64_t index : indexes) {
          auto &vec = FPK_table[index];
          vec.erase(std::remove(vec.begin(), vec.end(), key.first), vec.end());
          auto &vec1 = TNK_table[index];
          vec1.erase(std::remove(vec1.begin(), vec1.end(), key.first),
                     vec1.end());
        }
        if (cbf.Count(key.first, hashval1, hashval2) != 0) {
          FPK.erase(key.first);
          update_FPK.insert(key.first);
        }
      }
    }
    cbf.transferBloom();
  }

  vector<uint32_t> batch_insert_othello(vector<pair<K, V>> toInsert) {

    vector<uint32_t> flipped_indexes{};
    // vector<K> negative_keys(NK.begin(), NK.end());
    vector<K> truepositive_keys(update_TPK.begin(), update_TPK.end());
    vector<K> falsepositive_keys(update_FPK.begin(), update_FPK.end());
    for (K val : truepositive_keys) {
      PK.insert(val);
    }
    for (K val : falsepositive_keys) {
      FPK.insert(val);
    }
    for (int i = 0; i < truepositive_keys.size(); i++) {

      uint32_t hashval1 = hashA(truepositive_keys[i]) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(truepositive_keys[i]) & 0xFFFFFFFF;

      if (!othello.insert_on_demand(pair<K, V>(truepositive_keys[i], 1),
                                    flipped_indexes, hashval1, hashval2)) {
        flipped_indexes.clear();
        flipped_indexes.push_back(0xffffffff);
        return flipped_indexes;
      }
    }

    for (int i = 0; i < update_FPK.size(); i++) {

      uint32_t hashval1 = hashA(falsepositive_keys[i]) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(falsepositive_keys[i]) & 0xFFFFFFFF;

      if (!othello.insert_on_demand(pair<K, V>(falsepositive_keys[i], 0),
                                    flipped_indexes, hashval1, hashval2)) {
        // cout << "othello is too full to insert update false positive!" <<
        // endl;
        flipped_indexes.clear();
        flipped_indexes.push_back(0xffffffff);
        return flipped_indexes;
      }
    }
    flipped_indexes.clear();
    return flipped_indexes;
  }

  vector<uint32_t> batch_delete_othello() {
    vector<uint32_t> flipped_indexes{};

    vector<K> truepositive_keys(update_TPK.begin(), update_TPK.end());
    vector<K> falsepositive_keys(update_FPK.begin(), update_FPK.end());

    for (int i = 0; i < falsepositive_keys.size(); i++) {

      uint32_t hashval1 = hashA(falsepositive_keys[i]) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(falsepositive_keys[i]) & 0xFFFFFFFF;

      othello.erase(falsepositive_keys[i], hashval1, hashval2);
    }

    for (int i = 0; i < truepositive_keys.size(); i++) {

      uint32_t hashval1 = hashA(truepositive_keys[i]) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(truepositive_keys[i]) & 0xFFFFFFFF;

      othello.erase(truepositive_keys[i], hashval1, hashval2);
    }
    return flipped_indexes;
  }

  bool rebuild_othello(uint64_t &startIndex) {
    vector<K> positive_keys(PK.begin(), PK.end());

    vector<K> falsepositive_keys(FPK.begin(), FPK.end());

    othello = ControlPlaneOthello<K, V, 1, 0>(
        startIndex, startIndex + 1, seed1, seed2,
        positive_keys.size() + FPK.size(), this->o_ratio);
    startIndex += 2;
    for (uint64_t key : positive_keys) {
      // uint32_t hashval1 = HashUtil::MurmurHash64(key ^ seed1) & 0xFFFFFFFF;
      // uint32_t hashval2 = HashUtil::MurmurHash64(key ^ seed2) & 0xFFFFFFFF;

      uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;

      if (!othello.insert(pair<K, V>(key, 1), hashval1, hashval2)) {
        startIndex++;
        return rebuild_othello(startIndex);
      }
    }

    for (int i = 0; i < falsepositive_keys.size(); i++) {

      uint32_t hashval1 = hashA(falsepositive_keys[i]) & 0xFFFFFFFF;
      uint32_t hashval2 = hashB(falsepositive_keys[i]) & 0xFFFFFFFF;

      if (!othello.insert(pair<K, V>(falsepositive_keys[i], 0), hashval1,
                          hashval2)) {
        startIndex++;
        return rebuild_othello(startIndex);
      }
    }
    return true;
  }

  int updateIndex(int startIndex) {
    // for (BloomFilter<Key> &filter : this->filters) {
    //   for (int i = 0; i < filter.hashIndex.size(); i++) {
    //     filter.hashIndex[i] = startIndex;
    //     startIndex++;
    //   }
    // }
    // startIndex += cbf.m_num_hashes;
    startIndex = othello.indexB + 1;
    return startIndex;
  }

  uint64_t getMemoryCost() const {
    uint64_t total = (cbf.m_width + 7) * (1 + cbf.m_n_counting_bits) / 8 +
                     othello.getMemoryCost();

     
    total += sizeof(TNK_table);
     
    total += cbf.m_width * sizeof(std::vector<K>);
     
    for (size_t i = 0; i < cbf.m_width; ++i) {
      total += TNK_table[i].capacity() * sizeof(K);
    }

     
    total += sizeof(FPK_table);
     
    total += cbf.m_width * sizeof(std::vector<K>);
     
    for (size_t i = 0; i < cbf.m_width; ++i) {
      total += FPK_table[i].capacity() * sizeof(K);
    }

    total += sizeof(PK);
    total += PK.size() * sizeof(void *);
    total += PK.bucket_count() * (sizeof(K) + sizeof(void *));

    total += sizeof(NK);
    total += NK.size() * sizeof(void *);
    total += NK.bucket_count() * (sizeof(K) + sizeof(void *));

    total += sizeof(FPK);
    total += FPK.size() * sizeof(void *);
    total += FPK.bucket_count() * (sizeof(K) + sizeof(void *));

    return total;
  }

  uint64_t getNumofKeysToStore() const {

    uint64_t total = 0;

    for (size_t i = 0; i < cbf.m_width; ++i) {
      total += TNK_table[i].size();
    }

    for (size_t i = 0; i < cbf.m_width; ++i) {
      total += FPK_table[i].size();
    }

    total += PK.size();
    total += NK.size();
    total += FPK.size();
    return total;
  }
};

#endif