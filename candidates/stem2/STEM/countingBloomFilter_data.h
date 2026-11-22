

#include "countingBloomFilter_control.h"
#include <cstdint>

template <typename T> class CountingBloomFilter_data {

public:
  uint64_t m_width;
  int m_num_hashes;
  int m_n_counting_bits;
  uint64_t m_insert_counter;
  uint64_t m_n_max;
  std::shared_ptr<std::vector<bool>> bloom;
  std::shared_ptr<std::vector<bool>> m_bits;

  uint64_t startIndex;

  void operator=(const CountingBloomFilter_data<T> &cbf_data) {
    this->m_width = cbf_data.m_width;
    this->m_insert_counter = cbf_data.m_insert_counter;
    this->m_n_counting_bits = cbf_data.m_n_counting_bits;
    this->m_num_hashes = cbf_data.m_num_hashes;
    this->m_n_max = cbf_data.m_n_max;
    this->startIndex = cbf_data.startIndex;
    this->bloom = cbf_data.bloom;
    this->m_bits = cbf_data.m_bits;
  }

  int checkDeltaBF(CountingBloomFilter_control<T> &CBF){
    int length = (*(CBF.bloom)).size();
    int count = 0;
    for(int i = 0; i < length; i++){
      if((*bloom)[i] != (*(CBF.bloom))[i]){
        count++;
      }
    }
    return count;
  }

  void install(CountingBloomFilter_control<T> &CBF) {
    this->m_width = CBF.m_width;
    this->m_insert_counter = CBF.m_insert_counter;
    this->m_n_counting_bits = CBF.m_n_counting_bits;
    this->m_num_hashes = CBF.m_num_hashes;
    this->m_n_max = CBF.m_n_max;
    this->startIndex = CBF.startIndex;
    // this->bloom = CBF.bloom;
    this->bloom = std::make_shared<std::vector<bool>>(*(CBF.bloom));
    this->m_bits = CBF.m_bits;
  }

  bool query_bloom(const T &item, uint32_t hashval1, uint32_t hashval2) const {

    bool isexist = true;
    for (int i = 0; i < this->m_num_hashes; i++) {
      uint64_t hashvalue = hashval1 + (i + startIndex) * hashval2;
      uint64_t counter_index = hashvalue % m_width;
      if ((*bloom)[counter_index] == 0) {
        return false;
      }
    }
    return true;
  }


  uint64_t query(const T &item, uint32_t hashval1, uint32_t hashval2) const {
    int curr_count = 0;
    for (int i = 0; i < m_num_hashes; i++) {
      uint64_t hashvalue = hashval1 + (i + startIndex) * hashval2;
      uint64_t counter_index = hashvalue % m_width;

      std::vector<uint64_t> indices(m_n_counting_bits);
      std::iota(indices.begin(), indices.end(), 0);

      for (size_t j = 0; j < indices.size(); ++j) {
        indices[j] = counter_index + j * m_width;
      }

      int pow = 0;

      for (auto it = indices.rbegin(); it != indices.rend(); ++it) {
        uint64_t k = *it;
        curr_count += (*m_bits)[k] * (1 << pow);
        // cout << "(" << (*m_bits)[k] << "," << k << ") " << endl;
        pow++;
      }
      if (curr_count > 0) {
        // cout<<i<<endl;
        break;
      }
    }
    return curr_count;
  }

  
  std::vector<uint64_t> BloomHash(const T &item, uint32_t hashval1,
                                  uint32_t hashval2) const {
    std::vector<uint64_t> result(m_num_hashes);
    std::iota(result.begin(), result.end(), 0);
    //   std::for_each(result.begin(), result.end(),
    //                 [&item, this](uint64_t &n) { n = m_hasher(item, n); });

    for (int i = 0; i < m_num_hashes; i++) {
      result.push_back(hashval1 + (i + startIndex) * hashval2);
    }
    return result;
  }
  std::vector<uint64_t> CounterBitIndices(uint64_t hashvalue) const {
    uint64_t counter_index = hashvalue % m_width;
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

  uint64_t Count(const T &item, uint32_t hashval1, uint32_t hashval2) const {
    int min_count = (1 << m_n_counting_bits) - 1; // full counter value
    for (const uint64_t &hash_value : BloomHash(item, hashval1, hashval2)) {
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
};