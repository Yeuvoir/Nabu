#ifndef XBSS_DATA_H
#define XBSS_DATA_H

#include "XBSS_control.h"
// #include "cuckoo.h"
#include "countingBloomFilter_data.h"
#include <cstdint>
#include <iostream>
#include <vector>

/**
 * Client side structure for quering keys and updating it's key set.
 */
template <typename K, class V> class XBSS_data {
public:
  DataPlaneOthello<K, V, 1, 0> othello;
  CountingBloomFilter_data<K> cbf_data;
  CountingBloomFilter_control<K> cbf;

  // vector<Hasher32<K>> h;

  uint64_t seed1;
  uint64_t seed2;

  Hasher64<K> hashA;
  Hasher64<K> hashB;

  XBSS_data() {}

  
  XBSS_data(XBSS_control<K, V> &vo_control) {

    this->cbf = vo_control.cbf;
    this->cbf_data = install(vo_control.cbf);
    this->othello = DataPlaneOthello<K, V, 1, 0>(vo_control.othello);
    // this->h = vo_control.h;

    this->seed1 = vo_control.seed1;
    this->seed2 = vo_control.seed2;
    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);
  }

  XBSS_data(const XBSS_data<K, V> &other) {
    this->cbf = other.cbf;
    this->cbf_data = other.cbf_data;
    this->othello = DataPlaneOthello<K, V, 1, 0>(other.othello);
    this->seed1 = other.seed1;
    this->seed2 = other.seed2;
    // this->h = other.h;
    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);
  }

  int checkDeltaX(XBSS_control<K, V> &vo_control){
    int count = cbf_data.checkDeltaBF(vo_control.cbf);
    return count;
  }

  int checkDeltaX2(XBSS_control<K, V> &vo_control){
    int count = othello.checkDeltaOthello(vo_control.othello);
    return count;
  }

  
  void install(XBSS_control<K, V> &vo_control) {
    // this->vf = vo_control.vf;
    this->cbf = vo_control.cbf;
    this->othello = DataPlaneOthello<K, V, 1, 0>(vo_control.othello);
    // this->h = vo_control.h;
    this->seed1 = vo_control.seed1;
    this->seed2 = vo_control.seed2;

    this->cbf_data.install(vo_control.cbf);
    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);
  }

  
  void operator=(XBSS_data<K, V> const &vo_data) {
    // this->vf = vo_data.vf;
    this->cbf = vo_data.cbf;
    this->cbf_data = vo_data.cbf_data;
    this->othello = DataPlaneOthello<K, V, 1, 0>(vo_data.othello);
    // this->h = vo_data.h;
    this->seed1 = vo_data.seed1;
    this->seed2 = vo_data.seed2;
    hashA = Hasher64<K>(seed1);
    hashB = Hasher64<K>(seed2);
  }

  V query(const K key) {
    bool vf_query;

    uint32_t hashval1 = hashA(key) & 0xFFFFFFFF;
    uint32_t hashval2 = hashB(key) & 0xFFFFFFFF;
    if (cbf_data.query_bloom(key, hashval1, hashval2)) {
      vf_query = true;
    } else {
      vf_query = false;
    }
    if (vf_query) {
      V v;
      othello.query(key, v, hashval1, hashval2);
      return v;
    } else {
      return (V)0;
    }
  }

  V query(const K key, uint32_t hashval1, uint32_t hashval2) {
    bool vf_query;
    if (cbf_data.query_bloom(key, hashval1, hashval2)) {
      vf_query = true;
    } else {
      vf_query = false;
    }
    if (vf_query) {
      V v;
      othello.query(key, v, hashval1, hashval2);
      return v;
    } else {
      return (V)0;
    }
  }


  vector<V> batch_query(const vector<K> keys) {
    vector<V> results;
    for (int i = 0; i < keys.size(); i++) {
      bool vf_query;

      if (cbf_data.query(keys[i]))
        vf_query = true;
      else
        vf_query = false;
      if (vf_query) {
        V v;
        othello.query(keys[i], v);

        results.push_back(v);
      } else {
        results.push_back((V)0);
      }
    }
    return results;
  }


  /**
   * Gets the memory cost of the structure.
   * @returns The memory consumption of the structure..
   */
  uint64_t getMemoryCost() const {
    // cout << "cbf size: " << (cbf.m_width + 7) / 8 << endl;
    // cout << "othello: " << othello.getMemoryCost() << endl;
    return (cbf.m_width + 7) / 8 + othello.getMemoryCost();
  }
};

#endif