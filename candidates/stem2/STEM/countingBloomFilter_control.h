/*A Counting Bloom Filter implementation
    author : Serhat Istin
           : istins@gmail.com
*/

#ifndef COUNTING_BLOOM_FILTER_H
#define COUNTING_BLOOM_FILTER_H

#include <math.h>

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numeric>
#include <vector>

#include "../utils/common.h"
#include "../utils/hash.h"
#include "../utils/hashutil.h"

/*
------------------------------------------------------------------------------------------
1) Kappa star values taken from :
Kim K, Jeong Y, Lee Y, Lee S. Analysis of Counting Bloom Filters Used for Count
thresholding. Electronics. 2019; 8(7):779.
https://doi.org/10.3390/electronics8070779
------------------------------------------------------------------------------------------
2) False positives for regular conting Bloom Filters taken from :
https://arxiv.org/pdf/1804.04777.pdf :

Optimizing Bloom Filter: Challenges, Solutions,
and Comparisons
------------------------------------------------------------------------------------------
*/

// each bool in std::vector<bool> takes up 1 bit :
// see : https://en.cppreference.com/w/cpp/container/vector_bool
// using Bits = std::vector<bool>;

template <typename T> class CountingBloomFilter_control {
public:
  uint64_t m_width;
  int m_num_hashes;
  int m_n_counting_bits;
  uint64_t m_insert_counter;
  // safe #  max inserts.
  uint64_t m_n_max;
  uint64_t startIndex;

  std::shared_ptr<std::vector<bool>> m_bits;
  std::shared_ptr<std::vector<bool>> bloom;

  vector<uint64_t> modifyIndex;

  vector<Hasher32<T>> h;

  CountingBloomFilter_control() {}

  void operator=(const CountingBloomFilter_control<T> &obj) {
    this->m_width = obj.m_width;
    this->m_num_hashes = obj.m_num_hashes;
    this->m_n_counting_bits = obj.m_n_counting_bits;
    this->m_insert_counter = obj.m_insert_counter;
    this->m_n_max = obj.m_n_max;
    this->m_bits = obj.m_bits;
    this->h = obj.h;
    this->bloom = obj.bloom;
    this->startIndex = obj.startIndex;
  }

  CountingBloomFilter_control(uint64_t n_expected, int ncount_bits, double p = 0.03) {
    m_insert_counter = 0;
    m_n_counting_bits = ncount_bits;
    AutoSetParameters(n_expected, p);
    //   m_hasher = Hasher32<T>(uint32_t(InputBase::rand()));
    for (int i = 0; i < m_num_hashes; ++i) {
      h.push_back(Hasher32<T>(uint32_t(InputBase::rand())));
    }
  }

  void init(uint64_t n_expected, int ncount_bits, uint64_t &startIndex,
            double p = 0.15) {
    m_insert_counter = 0;
    m_n_counting_bits = ncount_bits;
    AutoSetParameters(n_expected, p);
    this->startIndex = startIndex;
    startIndex += m_num_hashes;
  }

  ~CountingBloomFilter_control() {}

  void AutoSetParameters(uint64_t n, double p) {
    const double kappa_stars[30] = {
        0.6931, 0.9326, 1.1635, 1.3893, 1.6117, 1.8317, 2.0498, 2.2664,
        2.4818, 2.6963, 2.9099, 3.1228, 3.3351, 3.5469, 3.7582, 3.9690,
        4.1795, 4.3896, 4.5995, 4.8090, 5.0183, 5.2274, 5.4362, 5.6448,
        5.8533, 6.0616, 6.2697, 6.4776, 6.6854, 6.8931};

    const uint64_t max_allowed_nbits = 48E9;
    m_n_max = n;
    const int theta = (1 << m_n_counting_bits) - 1;
    double kappa = 0;
    if (theta >= 31) {
      kappa = 0.2037 * theta + 0.9176;
    } else {
      kappa = kappa_stars[theta - 1];
    }

    m_width = uint64_t(ceil(-double(n) * log(p) / pow(log(2), 2)));
    m_num_hashes = int(ceil((double(m_width) / double(n)) * log(2)));
    if (m_width * m_n_counting_bits > max_allowed_nbits) {
      std::cout << "WARNING : too many expected items and not enough memory \n";
      m_width = max_allowed_nbits / m_n_counting_bits;
      std::cout << "\t setting n from " << n << std::setprecision(2) << " to "
                << double(m_width) << "\n";
      n = m_width;
      m_n_max =
          uint64_t(ceil((double(m_width) / double(m_num_hashes)) * kappa));
      // use m/n =1 uniform then
      m_num_hashes = int(ceil(kappa));
      // m_num_hashes = 2;
    }

    m_bits = std::make_shared<std::vector<bool>>(m_width * m_n_counting_bits);
    bloom = std::make_shared<std::vector<bool>>(m_width);
    return;
  }

  std::vector<uint64_t> BloomHash(const T &item) const {
    std::vector<uint64_t> result(m_num_hashes);
    std::iota(result.begin(), result.end(), 0);
    //   std::for_each(result.begin(), result.end(),
    //                 [&item, this](uint64_t &n) { n = m_hasher(item, n); });

    for (int i = 0; i < m_num_hashes; i++) {
      result[i] = h[i](item);
    }
    return result;
  }

  std::vector<uint64_t> BloomHash(const T &item, uint32_t hashval1,
                                  uint32_t hashval2) const {
    std::vector<uint64_t> result(m_num_hashes);
    std::iota(result.begin(), result.end(), 0);
    // std::for_each(result.begin(), result.end(),
    //               [&item, this](uint64_t &n) { n = m_hasher(item, n); });

    for (int i = 0; i < m_num_hashes; i++) {
      result[i] = hashval1 + (i + startIndex) * hashval2;
    }

    return result;
  }


  uint64_t Counter() const { return m_insert_counter; }

   
  std::vector<uint64_t> CounterBitIndices(uint64_t hashvalue) const {
    uint64_t counter_index = hashvalue % m_width;
    // cout<<"bloom filter: "<<counter_index<<endl;
    std::vector<uint64_t> indices(m_n_counting_bits);
    std::iota(indices.begin(), indices.end(), 0);
    std::for_each(indices.begin(), indices.end(),
                  [&counter_index, this](uint64_t &n) {
                    n = counter_index + n * m_width;
                  });
    // for (size_t i = 0; i < indices.size(); ++i) {
    //   indices[i] = counter_index + i * m_width;
    // }
    return indices;
  }


  void transferBloom() {

    for (size_t i = 0; i < m_width; ++i) {
      std::vector<uint64_t> indices(m_n_counting_bits);
      std::iota(indices.begin(), indices.end(), 0);

      for (size_t j = 0; j < indices.size(); ++j) {
        indices[j] = i + j * m_width;
      }

      int pow = 0;
      int curr_count = 0;
      for (auto it = indices.rbegin(); it != indices.rend(); ++it) {
        uint64_t k = *it;
        curr_count += (*m_bits)[k] * (1 << pow);
        pow++;
      }
      if (curr_count > 0) {
        (*bloom)[i] = true;
      } else {
        (*bloom)[i] = false;
      }
    }
  }


  void transferBloom(vector<uint64_t> indexes) {
    for (uint64_t index : indexes) {
      std::vector<uint64_t> indices(m_n_counting_bits);
      std::iota(indices.begin(), indices.end(), 0);
      for (size_t j = 0; j < indices.size(); ++j) {
        indices[j] = index + j * m_width;
      }

      int pow = 0;
      int curr_count = 0;
      for (auto it = indices.rbegin(); it != indices.rend(); ++it) {
        uint64_t k = *it;
        curr_count += (*m_bits)[k] * (1 << pow);
        pow++;
      }
      if (curr_count > 0) {
        (*bloom)[index] = true;
      }
    }
  }

  void IncrementCounter(const std::vector<uint64_t> &counter_bit_indices) {
     
    auto kpos =
        std::find_if(counter_bit_indices.rbegin(), counter_bit_indices.rend(),
                     [this](const auto &i) { return (*m_bits)[i] == 0; });
    if (kpos == counter_bit_indices.rend())
      return; // counter is saturated
    (*m_bits)[*kpos] = 1;
    std::for_each(counter_bit_indices.rbegin(), kpos,
                  [this](const uint64_t &j) { (*m_bits)[j] = !(*m_bits)[j]; });
    return;
  }

  void DecrementCounter(const std::vector<uint64_t> &counter_bit_indices) {
    if (counter_bit_indices.empty())
      return;

     
    auto first_one_pos =
        std::find_if(counter_bit_indices.rbegin(), counter_bit_indices.rend(),
                     [this](uint64_t i) { return (*m_bits)[i] == 1; });

    if (first_one_pos == counter_bit_indices.rend()) {
      return;  
    }

     
    (*m_bits)[*first_one_pos] = 0;

     
    std::for_each(counter_bit_indices.rbegin(), first_one_pos,
                  [this](uint64_t j) { (*m_bits)[j] = !(*m_bits)[j]; });
  }

   
  bool IsCounterZero(const std::vector<uint64_t> &counter_bit_indices) const {
    return std::all_of(counter_bit_indices.begin(), counter_bit_indices.end(),
                       [this](uint64_t i) { return (*m_bits)[i] == 0; });
  }

  void Insert(const T &item) {
    for (const uint64_t &hash_value : BloomHash(item)) {
      IncrementCounter(CounterBitIndices(hash_value));
    }
    m_insert_counter++;
  }

  void Insert(const T &item, uint32_t hashval1, uint32_t hashval2) {
    for (const uint64_t &hash_value : BloomHash(item, hashval1, hashval2)) {

      IncrementCounter(CounterBitIndices(hash_value));
    }
    m_insert_counter++;
  }

  void Remove(const T &item, uint32_t hashval1, uint32_t hashval2) {
    for (const uint64_t &hash_value : BloomHash(item, hashval1, hashval2)) {

      DecrementCounter(CounterBitIndices(hash_value));
    }
    m_insert_counter--;
  }

  uint64_t Count(const T &item) const {
    int min_count = (1 << m_n_counting_bits) - 1; // full counter value
    for (const uint64_t &hash_value : BloomHash(item)) {
      std::vector<uint64_t> indices = CounterBitIndices(hash_value);
      int curr_count = 0;
      int pow = 0;
      std::for_each(indices.rbegin(), indices.rend(),
                    [&curr_count, &pow, this](const uint64_t &i) {
                      curr_count += (*m_bits)[i] * (1 << pow);
                      pow++;
                    });
      if (curr_count < min_count) {
        min_count = curr_count;
      }
    }
    return min_count;
  }



  uint64_t Count(const T &item, uint32_t hashval1, uint32_t hashval2) const {
    int min_count = (1 << m_n_counting_bits) - 1; // full counter value
    for (const uint64_t &hash_value : BloomHash(item, hashval1, hashval2)) {
      // cout<<" hashval: "<<hash_value<<" ";
      std::vector<uint64_t> indices = CounterBitIndices(hash_value);
      int curr_count = 0;
      int pow = 0;
      std::for_each(indices.rbegin(), indices.rend(),
                    [&curr_count, &pow, this](const uint64_t &i) {
                      curr_count += (*m_bits)[i] * (1 << pow);
                      pow++;
                    });
      if (curr_count < min_count) {
        min_count = curr_count;
      }
    }
    return min_count;
  }


  vector<uint64_t> returnIndex(const T &item, uint32_t hashval1,
                               uint32_t hashval2) const {
    // int min_count = (1 << m_n_counting_bits) - 1; // full counter value
    vector<uint64_t> indexes;
    for (const uint64_t &hash_value : BloomHash(item, hashval1, hashval2)) {
      indexes.push_back(hash_value % m_width);
    }
    return indexes;
  }
};

#endif