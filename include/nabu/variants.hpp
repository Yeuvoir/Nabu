#pragma once

#include <x86intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <numeric>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif
#include <rapidhash.h>

#if defined(__AVX512F__) && defined(__AVX512BW__) && defined(__AVX512VBMI__) && defined(__AVX512VPOPCNTDQ__) && defined(__GFNI__) && \
    defined(__BMI2__) && defined(__VAES__) && defined(__AES__)
#define NABU_AB_AVX512 1
#endif

namespace nabu_variants {
using Key = uint64_t;
using Sets = std::vector<std::vector<Key>>;

struct Options {
  double load = 0.95;
  double last_load = 0.80;
  unsigned max_len = 12;

  unsigned levels = 4;
  unsigned margin = 4;
  unsigned threads = 1;
  bool verify = false;
  bool unbounded = false;
};

struct LevelStat {
  uint64_t keys = 0;
  uint64_t lines = 0;
  uint64_t bits = 0;
  uint64_t stored_bits = 0;
  uint64_t bumped = 0;
  uint64_t solves = 0;
};
struct BuildReport {
  double h0 = 0, avg_len = 0;
  unsigned max_len = 0;
  std::vector<unsigned> plane_bits;
  std::vector<LevelStat> levels;
  uint64_t fallback = 0;
  unsigned code_seeds = 1;
};

namespace detail {

struct AlignedLines {
  uint8_t *data = nullptr;
  size_t bytes = 0;
  AlignedLines() = default;
  explicit AlignedLines(size_t lines) : bytes(lines * 64) {
    data = static_cast<uint8_t *>(::operator new[](bytes, std::align_val_t(64)));
    std::memset(data, 0, bytes);
  }
  AlignedLines(const AlignedLines&) = delete;
  AlignedLines &operator=(const AlignedLines&) = delete;
  AlignedLines(AlignedLines &&other) noexcept : data(other.data), bytes(other.bytes) {
    other.data = nullptr;
    other.bytes = 0;
  }
  AlignedLines &operator=(AlignedLines &&other) noexcept {
    std::swap(data, other.data);
    std::swap(bytes, other.bytes);
    return *this;
  }
  ~AlignedLines() {
    if (data) ::operator delete[](data, std::align_val_t(64));
  }
};

inline uint64_t mix(uint64_t x) {
  x = (x ^ (x >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
  x = (x ^ (x >> 27)) * UINT64_C(0x94d049bb133111eb);
  return x ^ (x >> 31);
}

inline uint64_t route_hash(uint64_t code, uint64_t factor) {
  return uint64_t((static_cast<unsigned __int128>(code) * factor) >> 32);
}
inline uint64_t mulhi(uint64_t a, uint64_t b) {
#if defined(__BMI2__) && defined(__x86_64__)
  uint64_t low, high;
  asm("mulx %3, %0, %1" : "=r"(low), "=r"(high) : "d"(a), "rm"(b));
  return high;
#else
  return uint64_t((static_cast<unsigned __int128>(a) * b) >> 64);
#endif
}

inline constexpr uint8_t kAesSbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16};

inline uint8_t aes_xtime(uint8_t b) {
  return uint8_t((b << 1) ^ ((b >> 7) * 0x1b));
}

inline void aes_round(uint8_t state[16], const uint8_t round_key[16]) {
  uint8_t t[16];
  for (unsigned c = 0; c < 4; ++c)
    for (unsigned r = 0; r < 4; ++r) t[4 * c + r] = kAesSbox[state[4 * ((c + r) & 3) + r]];
  for (unsigned c = 0; c < 4; ++c) {
    const uint8_t *a = t + 4 * c;
    const uint8_t all = uint8_t(a[0] ^ a[1] ^ a[2] ^ a[3]);
    for (unsigned r = 0; r < 4; ++r)
      state[4 * c + r] = uint8_t(a[r] ^ all ^ aes_xtime(uint8_t(a[r] ^ a[(r + 1) & 3])) ^ round_key[4 * c + r]);
  }
}

inline uint64_t key_code(const void *bytes, size_t length, uint64_t seed) {
  const uint64_t h = rapidhash_withSeed(bytes, length, seed);
#if defined(NABU_AB_CODE_BITS)
  static_assert(NABU_AB_CODE_BITS > 0 && NABU_AB_CODE_BITS < 64);
  return mix(h & ((uint64_t(1) << NABU_AB_CODE_BITS) - 1));
#else
  return h;
#endif
}
}

template<class K>
struct KeyTraits {
  static uint64_t code_of(const K &key, uint64_t seed) {
    if constexpr (std::integral<K> && sizeof(K) <= sizeof(uint64_t)) {
      const uint64_t word = static_cast<uint64_t>(key);
      return detail::key_code(&word, sizeof(word), seed);
    } else if constexpr (std::convertible_to<const K &, std::string_view>) {
      const std::string_view bytes(key);
      return detail::key_code(bytes.data(), bytes.size(), seed);
    } else {
      static_assert(std::has_unique_object_representations_v<K>, "Nabu: a fixed-size key must be its bytes");
      return detail::key_code(&key, sizeof(K), seed);
    }
  }
};

namespace detail {

inline std::vector<unsigned> package_merge(const std::vector<uint64_t> &weights, unsigned limit) {
  const size_t n = weights.size();
  std::vector<unsigned> length(n, 0);
  if (n <= 1) return length;
  if (limit < 64 && (size_t(1) << limit) < n) throw std::invalid_argument("packageMerge: length limit too small");
  std::vector<size_t> by_weight(n);
  std::iota(by_weight.begin(), by_weight.end(), 0);
  std::sort(by_weight.begin(), by_weight.end(), [&](size_t a, size_t b) { return weights[a] < weights[b]; });
  struct Node {
    uint64_t weight;
    int64_t leaf, left, right;
  };
  std::vector<Node> pool;
  pool.reserve(3 * n * limit + 8);
  std::vector<int64_t> previous;
  for (unsigned level = 0; level < limit; ++level) {
    std::vector<int64_t> leaves(n), packages, merged;
    for (size_t i = 0; i < n; ++i) {
      pool.push_back({weights[by_weight[i]], int64_t(by_weight[i]), -1, -1});
      leaves[i] = int64_t(pool.size() - 1);
    }
    for (size_t i = 0; i + 1 < previous.size(); i += 2) {
      const uint64_t weight = pool[size_t(previous[i])].weight + pool[size_t(previous[i + 1])].weight;
      pool.push_back({weight, -1, previous[i], previous[i + 1]});
      packages.push_back(int64_t(pool.size() - 1));
    }
    merged.resize(leaves.size() + packages.size());
    std::merge(leaves.begin(), leaves.end(), packages.begin(), packages.end(), merged.begin(),
               [&](int64_t a, int64_t b) { return pool[size_t(a)].weight < pool[size_t(b)].weight; });
    previous.swap(merged);
  }

  std::vector<int64_t> stack(previous.begin(), previous.begin() + ptrdiff_t(2 * n - 2));
  while (!stack.empty()) {
    const Node &node = pool[size_t(stack.back())];
    stack.pop_back();
    if (node.leaf >= 0) {
      ++length[size_t(node.leaf)];
    } else {
      stack.push_back(node.left);
      stack.push_back(node.right);
    }
  }
  return length;
}

inline void transpose64(const uint64_t *in, uint64_t *out) {
#if defined(__AVX512F__)
  __m512i rows[8];
  for (unsigned i = 0; i < 8; ++i) rows[i] = _mm512_load_si512(reinterpret_cast<const void *>(in + 8 * i));

  const auto swap_halves = [](__m512i &lo, __m512i &hi, unsigned size, uint64_t select) {
    const __m512i t = _mm512_and_si512(_mm512_xor_si512(_mm512_srli_epi64(lo, size), hi), _mm512_set1_epi64(int64_t(select)));
    lo = _mm512_xor_si512(lo, _mm512_slli_epi64(t, size));
    hi = _mm512_xor_si512(hi, t);
  };
  for (unsigned i = 0; i < 4; ++i) swap_halves(rows[i], rows[i + 4], 32, UINT64_C(0x00000000FFFFFFFF));
  for (unsigned i : {0u, 1u, 4u, 5u}) swap_halves(rows[i], rows[i + 2], 16, UINT64_C(0x0000FFFF0000FFFF));
  for (unsigned i : {0u, 2u, 4u, 6u}) swap_halves(rows[i], rows[i + 1], 8, UINT64_C(0x00FF00FF00FF00FF));

  const __m512i select4 = _mm512_set1_epi64(INT64_C(0x0F0F0F0F0F0F0F0F));
  const __m512i select2 = _mm512_set1_epi64(INT64_C(0x3333333333333333));
  const __m512i select1 = _mm512_set1_epi64(INT64_C(0x5555555555555555));
  for (unsigned i = 0; i < 8; ++i) {
    __m512i a = rows[i];
    __m512i t = _mm512_and_si512(_mm512_xor_si512(_mm512_srli_epi64(a, 4), _mm512_shuffle_i64x2(a, a, _MM_SHUFFLE(1, 0, 3, 2))), select4);
    a = _mm512_mask_xor_epi64(a, 0x0F, a, _mm512_slli_epi64(t, 4));
    a = _mm512_mask_xor_epi64(a, 0xF0, a, _mm512_shuffle_i64x2(t, t, _MM_SHUFFLE(1, 0, 3, 2)));
    t = _mm512_and_si512(_mm512_xor_si512(_mm512_srli_epi64(a, 2), _mm512_permutex_epi64(a, _MM_SHUFFLE(1, 0, 3, 2))), select2);
    a = _mm512_mask_xor_epi64(a, 0x33, a, _mm512_slli_epi64(t, 2));
    a = _mm512_mask_xor_epi64(a, 0xCC, a, _mm512_permutex_epi64(t, _MM_SHUFFLE(1, 0, 3, 2)));
    t = _mm512_and_si512(_mm512_xor_si512(_mm512_srli_epi64(a, 1), _mm512_permutex_epi64(a, _MM_SHUFFLE(2, 3, 0, 1))), select1);
    a = _mm512_mask_xor_epi64(a, 0x55, a, _mm512_slli_epi64(t, 1));
    a = _mm512_mask_xor_epi64(a, 0xAA, a, _mm512_permutex_epi64(t, _MM_SHUFFLE(2, 3, 0, 1)));
    _mm512_store_si512(reinterpret_cast<void *>(out + 8 * i), a);
  }
#else
  uint64_t a[64];
  std::memcpy(a, in, sizeof a);
  uint64_t select = UINT64_C(0x00000000FFFFFFFF);
  for (unsigned size = 32; size != 0; size >>= 1, select ^= select << size)
    for (unsigned k = 0; k < 64; k = ((k | size) + 1) & ~size) {
      const uint64_t t = ((a[k] >> size) ^ a[k | size]) & select;
      a[k] ^= t << size;
      a[k | size] ^= t;
    }
  std::memcpy(out, a, sizeof a);
#endif
}
}

template<class KeyType = Key>
class Nabu {
  using Traits = KeyTraits<KeyType>;
  struct Build;

 public:
  using Code = uint64_t;

  static constexpr unsigned kTOffset = 55;
  static constexpr unsigned kThresholdOffset = 63;
#if defined(AB_NO_T)
  static constexpr bool kShared = false;
  static constexpr unsigned kPlaneRegionBytes = 63;
  static constexpr unsigned kPlaneRegionBits = 8 * kPlaneRegionBytes;
  static constexpr unsigned kSolutionBits = kPlaneRegionBits;
#else
  static constexpr bool kShared = true;
  static constexpr unsigned kPlaneRegionBytes = kTOffset;
  static constexpr unsigned kPlaneRegionBits = 8 * kPlaneRegionBytes;
  static constexpr unsigned kSolutionBits = kPlaneRegionBits + 64;
#endif
  static constexpr unsigned kMaskQwords = (kPlaneRegionBits + 63) / 64;
  static constexpr unsigned kMaxCodeLength = 16;

  explicit Nabu(const std::vector<std::vector<KeyType>> &sets, uint64_t seed = 1, Options options = {},
                       BuildReport *report = nullptr) {
    BuildReport local_report;
    BuildReport &stats = report ? *report : local_report;
    stats = {};

    if (options.max_len > kMaxCodeLength) throw std::invalid_argument("Nabu: max_len must be <= 16");
    Build build;
    build.margin = std::min(options.margin, kSolutionBits);
    build.threads = options.threads ? options.threads : std::max(1u, std::thread::hardware_concurrency());
    build_code(sets, options, build, stats);
    plan_layout(sets, build);
    stats.plane_bits.assign(plane_width_, plane_width_ + max_code_length_);

    for (unsigned attempt = 1;; ++attempt) {
      if (attempt > 64) throw std::runtime_error("Nabu: could not build under 64 code seeds");
      code_seed_ = detail::mix(seed ^ (UINT64_C(0x6a09e667f3bcc909) * attempt));
      try {
        build_all(sets, seed, options, build, stats);
      } catch (const std::runtime_error&) {
        continue;
      }
      if (!colliding()) {
        stats.code_seeds = attempt;
        break;
      }
    }
    if (options.verify)
      for (uint32_t c = 0; c < sets.size(); ++c)
        for (const KeyType &key : sets[c])
          if (lookup(key) != c || lookup_reference(key) != c) throw std::logic_error("Nabu validation failed");
  }

 private:
  void build_all(const std::vector<std::vector<KeyType>> &sets, uint64_t seed, const Options &options,
                const Build &build, BuildReport &stats) {
    stats.levels.clear();
    stats.fallback = 0;
    levels_.clear();
    fallback_codes_.clear();
    fallback_labels_.clear();

    uint64_t key_count = 0, code_bits = 0;
    for (size_t c = 0; c < sets.size(); ++c) {
      key_count += sets[c].size();
      code_bits += sets[c].size() * build.code_length[c];
    }
    std::vector<Entry> remaining;
    if (max_code_length_ == 0) {

      Level level;
      level.table = detail::AlignedLines(1);
      set_input(level);
      levels_.push_back(std::move(level));
      LevelStat stat;
      stat.keys = key_count;
      stat.lines = 1;
      stats.levels.push_back(stat);
    } else {
      const unsigned level_count = std::max(1u, options.levels);
      for (unsigned l = 0; l < level_count || (options.unbounded && !remaining.empty()); ++l) {
        if (l >= 1000) throw std::runtime_error("Nabu: unbounded tail did not finish in 1000 levels");

        const double load = l > 0 && l + 1 >= level_count ? options.last_load : options.load;
        if (l == 0) {

          const auto for_each_key = [&](auto &&visit) {
            for (size_t c = 0; c < sets.size(); ++c)
              for (const KeyType &key : sets[c]) visit(Traits::code_of(key, code_seed_), uint16_t(c));
          };
          remaining = build_level(for_each_key, key_count, code_bits, 0, seed, load, build, stats);
          continue;
        }
        if (remaining.empty()) break;
        const std::vector<Entry> offered = std::move(remaining);
        uint64_t offered_bits = 0;
        for (const Entry &e : offered) offered_bits += build.code_length[e.label];
        const auto for_each_key = [&](auto &&visit) {
          for (const Entry &e : offered) visit(e.code, e.label);
        };
        remaining = build_level(for_each_key, offered.size(), offered_bits, l, seed, load, build, stats);
      }
    }
    std::sort(remaining.begin(), remaining.end(), [](const Entry &a, const Entry &b) { return a.code < b.code; });
    fallback_codes_.reserve(remaining.size());
    fallback_labels_.reserve(remaining.size());
    for (const Entry &e : remaining) {
      fallback_codes_.push_back(e.code);
      fallback_labels_.push_back(e.label);
    }
    stats.fallback = remaining.size();
  }

  bool colliding() const {
    for (size_t i = 1; i < fallback_codes_.size(); ++i)
      if (fallback_codes_[i] == fallback_codes_[i - 1] && fallback_labels_[i] != fallback_labels_[i - 1]) return true;
    return false;
  }

 public:

  uint32_t lookup(const KeyType &key) const {
    uint32_t bits;
    const Code code = Traits::code_of(key, code_seed_);
#if defined(NABU_AB_AVX512)

    if (probe_state(levels_[0], state_vector(code, levels_[0]), code, bits)) [[likely]] return decode_table_[bits];
#else
    if (probe(levels_[0], code, bits)) [[likely]] return decode_table_[bits];
#endif
    return look_up_bumped(code);
  }

  uint32_t lookup_reference(const KeyType &key) const {
    const Code code = Traits::code_of(key, code_seed_);
    for (const Level &level : levels_) {
      uint32_t bits;
      if (probe_reference(level, code, bits)) return decode_table_[bits & code_mask_];
    }
    return look_up_fallback(code);
  }

  uint64_t table_bytes() const { return levels_.empty() ? 0 : levels_[0].table.bytes; }
  uint64_t overflow_bytes() const {
    uint64_t bytes = fallback_codes_.capacity() * sizeof(Code) + fallback_labels_.capacity() * sizeof(uint16_t);
    for (size_t l = 1; l < levels_.size(); ++l) bytes += levels_[l].table.bytes;
    return bytes;
  }

  uint64_t metadata_bytes() const {
    return sizeof(*this) + decode_table_.capacity() * sizeof(uint16_t) + levels_.capacity() * sizeof(Level);
  }

  uint64_t space_bytes() const { return table_bytes() + overflow_bytes() + metadata_bytes(); }
  unsigned max_code_length() const { return max_code_length_; }
  uint64_t fallback_bytes() const { return fallback_codes_.capacity() * sizeof(Code) + fallback_labels_.capacity() * sizeof(uint16_t); }
  std::vector<uint64_t> level_bytes() const {
    std::vector<uint64_t> bytes;
    for (const Level &level : levels_) bytes.push_back(level.table.bytes);
    return bytes;
  }
  std::vector<unsigned> plane_bits() const { return std::vector<unsigned>(plane_width_, plane_width_ + max_code_length_); }
  size_t levels() const { return levels_.size(); }
  static const char *kernel_name() {
#if defined(NABU_AB_AVX512)
    return "avx512-vbmi-gfni-vaes-vpopcntdq";
#else
    return "portable";
#endif
  }

 private:

  struct Block {
    uint64_t lo, hi;
  };
  struct Level {
    detail::AlignedLines table;
    uint64_t lines = 1, seed = 0;
    uint64_t route_factor = UINT64_C(1) << 32;
    uint64_t input[8] = {};
  };
  static void set_input(Level &level) {
    for (unsigned j = 0; j < 4; ++j) {
      level.input[2 * j] = kBlockOffsetLo * (j + 1);
      level.input[2 * j + 1] = level.seed ^ (kBlockOffsetHi * (j + 1));
    }
  }
  struct Entry {
    Code code;
    uint16_t label;
  };

  struct Build {
    std::vector<unsigned> code_length;
    std::vector<uint32_t> codeword;
    uint8_t planes_wider_than[kPlaneRegionBits] = {};
    unsigned margin = 4, threads = 1;
  };

  alignas(64) uint8_t mask_layout_[64] = {};
  uint64_t t_byte_masks_[kMaxCodeLength] = {};
  alignas(64) uint64_t code_bit_bytes_[8] = {};
  bool long_code_ = false;
  bool one_bit_ = false;
  alignas(64) uint32_t long_code_bit_bytes_[2][16] = {};
  unsigned plane_width_[kMaxCodeLength] = {};
  unsigned plane_offset_[kMaxCodeLength + 1] = {};
#if defined(AB_SCALAR)
  alignas(64) uint64_t scalar_masks[kMaxCodeLength][8] = {};
  uint8_t scalar_word[kMaxCodeLength][8] = {};
  unsigned scalar_words[kMaxCodeLength] = {};
#endif

  unsigned max_code_length_ = 0;
  uint32_t code_mask_ = 0;
  std::vector<uint16_t> decode_table_;

  std::vector<Level> levels_;
  std::vector<Code> fallback_codes_;
  uint64_t code_seed_ = 0;
  std::vector<uint16_t> fallback_labels_;

  static constexpr uint64_t kBlockOffsetLo = UINT64_C(0x9b05688c2b3e6c1f);
  static constexpr uint64_t kBlockOffsetHi = UINT64_C(0x510e527fade682d1);
  static constexpr uint64_t kRoundKeyLo = UINT64_C(0x4d65657052656769);
  static constexpr uint64_t kRoundKeyHi = UINT64_C(0x2545f4914f6cdd1d);

  static constexpr uint8_t kTByteSetsShort[8] = {0xff, 0x87, 0x35, 0x9c, 0x4e, 0xd7, 0xa3, 0xce};
  static constexpr uint8_t kTByteSetsLong[kMaxCodeLength] = {0x35, 0x87, 0xff, 0x9c, 0x4e, 0xd7, 0xa3, 0xce,
                                                             0x58, 0xef, 0xf5, 0xb0, 0xe9, 0xe5, 0x88, 0x80};
  static uint8_t t_byte_set(unsigned longest, unsigned k) {
    return longest <= 8 ? kTByteSetsShort[k & 7] : kTByteSetsLong[k];
  }

  static constexpr double kTableBitsPerCodeBit = 1.1;

  static Block aes3(uint64_t lo, uint64_t hi) {
#if defined(__AES__)
    const __m128i round_key = _mm_set_epi64x(int64_t(kRoundKeyHi), int64_t(kRoundKeyLo));
    __m128i x = _mm_set_epi64x(int64_t(hi), int64_t(lo));
    x = _mm_aesenc_si128(_mm_aesenc_si128(_mm_aesenc_si128(x, round_key), round_key), round_key);
    return {uint64_t(_mm_cvtsi128_si64(x)), uint64_t(_mm_extract_epi64(x, 1))};
#else
    uint8_t state[16], round_key[16];
    std::memcpy(state, &lo, 8);
    std::memcpy(state + 8, &hi, 8);
    std::memcpy(round_key, &kRoundKeyLo, 8);
    std::memcpy(round_key + 8, &kRoundKeyHi, 8);
    for (unsigned round = 0; round < 3; ++round) detail::aes_round(state, round_key);
    Block out;
    std::memcpy(&out.lo, state, 8);
    std::memcpy(&out.hi, state + 8, 8);
    return out;
#endif
  }

  static Block state_block(const Code &code, uint64_t seed, unsigned j) {
    return aes3(code ^ (kBlockOffsetLo * (j + 1)), seed ^ (kBlockOffsetHi * (j + 1)));
  }
  static void state_lanes(const Code &code, uint64_t seed, uint64_t lanes[8]) {
    for (unsigned j = 0; j < 4; ++j) {
      const Block b = state_block(code, seed, j);
      lanes[2 * j] = b.lo;
      lanes[2 * j + 1] = b.hi;
    }
  }

  static void mask_words(const uint64_t lanes[8], uint64_t words[8]) { std::memcpy(words, lanes, 64); }
  static uint64_t t_word(const uint64_t words[8]) {
    uint64_t t;
    std::memcpy(&t, reinterpret_cast<const uint8_t *>(words) + kTOffset, 8);
    return t;
  }
#if defined(__AVX512F__) && defined(__VAES__) && defined(__AES__)

  static __m512i state_vector(const Code &code, const Level &level) {
    return aes_rounds(_mm512_xor_si512(_mm512_maskz_set1_epi64(0x55, int64_t(code)), _mm512_loadu_si512(level.input)));
  }
  static __m512i aes_rounds(__m512i z) {

    alignas(64) static constexpr uint64_t kRoundKeys[8] = {kRoundKeyLo, kRoundKeyHi, kRoundKeyLo, kRoundKeyHi,
                                                           kRoundKeyLo, kRoundKeyHi, kRoundKeyLo, kRoundKeyHi};
    const __m512i round_key = _mm512_load_si512(reinterpret_cast<const void *>(kRoundKeys));
    return _mm512_aesenc_epi128(_mm512_aesenc_epi128(_mm512_aesenc_epi128(z, round_key), round_key), round_key);
  }
  static __m512i mask_words(__m512i z) { return z; }
#endif

  static void key_state(const Code &code, const Level &level, uint64_t words[8]) {
#if defined(__AVX512F__) && defined(__VAES__) && defined(__AES__)
    _mm512_storeu_si512(reinterpret_cast<void *>(words), mask_words(state_vector(code, level)));
#else
    uint64_t lanes[8];
    state_lanes(code, level.seed, lanes);
    mask_words(lanes, words);
#endif
  }

  static uint64_t line_hash(const Level &level, const Code &code) {
    return detail::route_hash(code, level.route_factor);
  }
  static uint64_t line_index(const Level &level, uint64_t h) { return detail::mulhi(h, level.lines); }
  static const uint8_t *line_of(const Level &level, uint64_t h) { return level.table.data + (line_index(level, h) << 6); }
  static unsigned tag_of(uint64_t h) { return unsigned(h) & 255; }

  void build_code(const std::vector<std::vector<KeyType>> &sets, const Options &options, Build &build, BuildReport &stats) {
    const size_t classes = sets.size();
    if (classes == 0 || classes > 65535) throw std::invalid_argument("Nabu: class count must be 1..65535");
    std::vector<uint64_t> weight;
    std::vector<uint32_t> symbol;
    uint64_t n = 0;
    for (uint32_t c = 0; c < classes; ++c)
      if (!sets[c].empty()) {
        weight.push_back(sets[c].size());
        symbol.push_back(c);
        n += sets[c].size();
      }
    build.code_length.assign(classes, 0);
    build.codeword.assign(classes, 0);
    unsigned min_limit = 0;
    while ((size_t(1) << min_limit) < weight.size()) ++min_limit;
    if (min_limit > kMaxCodeLength) throw std::invalid_argument("Nabu: too many non-empty classes for 16-bit codes");

    const unsigned max_limit = std::max(min_limit, std::min(options.max_len, kMaxCodeLength));
    std::vector<unsigned> best_lengths, short_lengths;
    double best_cost = std::numeric_limits<double>::infinity(), best_bits = 0, short_bits = 0;
    for (unsigned limit = min_limit; limit <= max_limit; ++limit) {
      std::vector<unsigned> lengths = detail::package_merge(weight, limit);
      double bits = 0;
      unsigned longest = 0;
      for (size_t i = 0; i < weight.size(); ++i) {
        bits += double(weight[i]) * lengths[i];
        longest = std::max(longest, lengths[i]);
      }
      if (longest <= 8) {
        short_lengths = lengths;
        short_bits = bits;
      }
      const double cost = kTableBitsPerCodeBit * bits + 16.0 * std::ldexp(1.0, int(longest));
      if (cost < best_cost) {
        best_cost = cost;
        best_bits = bits;
        best_lengths.swap(lengths);
      }
    }

    if (!short_lengths.empty() && *std::max_element(best_lengths.begin(), best_lengths.end()) > 8 && short_bits <= 1.002 * best_bits)
      best_lengths.swap(short_lengths);
    unsigned longest = 0;
    double average = 0, entropy = 0;
    for (size_t i = 0; i < weight.size(); ++i) {
      build.code_length[symbol[i]] = best_lengths[i];
      longest = std::max(longest, best_lengths[i]);
      average += double(weight[i]) * best_lengths[i] / double(n);
      entropy += double(weight[i]) / double(n) * std::log2(double(n) / double(weight[i]));
    }
    max_code_length_ = longest;

    std::vector<uint32_t> order(symbol.begin(), symbol.end());
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
      return build.code_length[a] != build.code_length[b] ? build.code_length[a] < build.code_length[b] : a < b;
    });
    uint32_t canonical = 0;
    unsigned previous_length = order.empty() ? 0 : build.code_length[order[0]];
    for (size_t i = 0; i < order.size(); ++i) {
      const unsigned length = build.code_length[order[i]];
      if (i) {
        ++canonical;
        canonical <<= (length - previous_length);
      }
      previous_length = length;
      uint32_t reversed = 0;
      for (unsigned k = 0; k < length; ++k) reversed |= ((canonical >> (length - 1 - k)) & 1u) << k;
      build.codeword[order[i]] = reversed;
    }
    code_mask_ = (1u << max_code_length_) - 1;
    decode_table_.assign(size_t(1) << max_code_length_, 0);
    for (uint32_t s : symbol)
      for (uint32_t tail = 0; tail < (1u << (max_code_length_ - build.code_length[s])); ++tail)
        decode_table_[build.codeword[s] | (tail << build.code_length[s])] = uint16_t(s);
    stats.h0 = entropy;
    stats.avg_len = average;
    stats.max_len = max_code_length_;
  }

  void plan_layout(const std::vector<std::vector<KeyType>> &sets, Build &build) {
    double keys_beyond[kMaxCodeLength] = {}, total = 0;
    for (size_t c = 0; c < sets.size(); ++c)
      for (unsigned k = 0; k < build.code_length[c]; ++k) {
        keys_beyond[k] += double(sets[c].size());
        total += double(sets[c].size());
      }
    for (unsigned k = 0; k < kMaxCodeLength; ++k) {
      t_byte_masks_[k] = 0;
      for (unsigned b = 0; b < 8; ++b)
        if (kShared && t_byte_set(max_code_length_, k) >> b & 1) t_byte_masks_[k] |= uint64_t(0xFF) << (8 * b);
    }
    if (max_code_length_ == 0) return;
    double ideal_bits[kMaxCodeLength];
    unsigned bytes[kMaxCodeLength] = {}, used = 0;
#if defined(AB_EQUAL_WIDTH)
    for (unsigned k = 0; k < max_code_length_; ++k) {
      bytes[k] = kPlaneRegionBytes / max_code_length_ + (k < kPlaneRegionBytes % max_code_length_ ? 1 : 0);
      ideal_bits[k] = 8.0 * bytes[k];
      used += bytes[k];
    }
#else
    for (unsigned k = 0; k < max_code_length_; ++k) {
      ideal_bits[k] = double(kPlaneRegionBits) * keys_beyond[k] / total;
      bytes[k] = unsigned(ideal_bits[k] / 8);
      used += bytes[k];
    }
#endif
    while (used < kPlaneRegionBytes) {
      unsigned neediest = 0;
      for (unsigned k = 1; k < max_code_length_; ++k)
        if (ideal_bits[k] - 8.0 * bytes[k] > ideal_bits[neediest] - 8.0 * bytes[neediest]) neediest = k;
      ++bytes[neediest];
      ++used;
    }
    for (unsigned k = 1; k < max_code_length_; ++k)
      if (bytes[k] > bytes[k - 1]) {
        bytes[0] += bytes[k] - bytes[k - 1];
        bytes[k] = bytes[k - 1];
      }
    for (unsigned k = 0; k < max_code_length_; ++k) {
      plane_width_[k] = 8 * bytes[k];
      plane_offset_[k + 1] = plane_offset_[k] + bytes[k];
      for (unsigned b = plane_offset_[k]; b < plane_offset_[k + 1]; ++b) {
        mask_layout_[b] = uint8_t(b - plane_offset_[k]);
      }
    }
    if (kShared)
      for (unsigned b = 0; b < 8; ++b) mask_layout_[kTOffset + b] = uint8_t(kTOffset + b);
    long_code_ = max_code_length_ > 8;
    one_bit_ = max_code_length_ == 1;

    for (unsigned k = 0; k < max_code_length_; ++k) {
      const unsigned width = plane_offset_[k + 1] - plane_offset_[k];
      const uint64_t plane = width ? ((width == 64 ? ~uint64_t(0) : (uint64_t(1) << width) - 1) << plane_offset_[k]) : 0;
      const uint64_t set = plane | (kShared ? uint64_t(t_byte_set(max_code_length_, k)) << kTOffset : 0);
#if defined(AB_SCALAR)

      scalar_words[k] = 0;
      for (unsigned q = 0; q < 8; ++q) {
        uint64_t m = 0;
        for (unsigned b = 0; b < 8; ++b)
          if (set >> (8 * q + b) & 1) m |= uint64_t(0xFF) << (8 * b);
        if (m) {
          scalar_word[k][scalar_words[k]] = uint8_t(q);
          scalar_masks[k][scalar_words[k]++] = m;
        }
      }
#endif
      if (!long_code_) {
        code_bit_bytes_[k] = set;
      } else {
        long_code_bit_bytes_[0][k] = uint32_t(set);
        long_code_bit_bytes_[1][k] = uint32_t(set >> 32);
      }
    }
    for (unsigned c = 0; c < kPlaneRegionBits; ++c) {
      unsigned planes = 0;
      while (planes < max_code_length_ && plane_width_[planes] > c) ++planes;
      build.planes_wider_than[c] = uint8_t(planes);
    }
  }

#if defined(NABU_AB_AVX512)

  static uint64_t byte_parities(__m512i x) {
    const __mmask64 code_bytes = __mmask64(~(uint64_t(1) << kThresholdOffset));
    return _cvtmask64_u64(_mm512_movepi8_mask(_mm512_maskz_gf2p8affine_epi64_epi8(code_bytes, x, _mm512_set1_epi64(0xFF), 0)));
  }
#if defined(AB_SCALAR)

  uint32_t scalar_code_bits(const uint64_t *x) const {
    uint32_t result = 0;
    for (unsigned k = 0; k < max_code_length_; ++k) {
      uint64_t parity = 0;
      for (unsigned j = 0; j < scalar_words[k]; ++j) parity ^= uint64_t(_mm_popcnt_u64(x[scalar_word[k][j]] & scalar_masks[k][j]));
      result |= uint32_t(parity & 1) << k;
    }
    return result;
  }
#endif

  uint32_t short_code_bits(uint64_t parities) const {
    const __m512i p = _mm512_set1_epi64(int64_t(parities));
    return _cvtmask8_u32(_mm512_test_epi64_mask(
        _mm512_popcnt_epi64(_mm512_and_si512(p, _mm512_load_si512(reinterpret_cast<const void *>(code_bit_bytes_)))), _mm512_set1_epi64(1)));
  }
#endif

  bool probe(const Level &level, const Code &code, uint32_t &bits) const {
#if defined(NABU_AB_AVX512)
    return probe_state(level, state_vector(code, level), line_hash(level, code), bits);
#else
    return probe_reference(level, code, bits);
#endif
  }
#if defined(NABU_AB_AVX512)

  [[gnu::always_inline]] inline bool probe_state(const Level &level, const __m512i z, uint64_t h, uint32_t &bits) const {
    const uint8_t *line = line_of(level, h);

    const bool is_long = long_code_, is_one_bit = one_bit_;
    const bool kept = tag_of(h) >= line[kThresholdOffset];
    const __m512i data = _mm512_load_si512(reinterpret_cast<const void *>(line));
#if defined(AB_SCALAR)
    (void)is_long;
    {

      const __m512i masks = is_one_bit ? z : _mm512_permutexvar_epi8(_mm512_load_si512(reinterpret_cast<const void *>(mask_layout_)), z);
      alignas(64) uint64_t x[8];
      _mm512_store_si512(reinterpret_cast<void *>(x), _mm512_and_si512(data, masks));
      bits = scalar_code_bits(x);
      return kept;
    }
#endif
    if (is_one_bit) {

      bits = uint32_t(std::popcount(byte_parities(_mm512_and_si512(data, z)))) & 1;
      return kept;
    }

    const __m512i masks = _mm512_permutexvar_epi8(_mm512_load_si512(reinterpret_cast<const void *>(mask_layout_)), z);
    const uint64_t parities = byte_parities(_mm512_and_si512(data, masks));
    if (!is_long) [[likely]] {
      bits = short_code_bits(parities);
      return kept;
    }

    const __m512i low = _mm512_set1_epi32(int32_t(uint32_t(parities)));
    const __m512i high = _mm512_and_si512(_mm512_set1_epi32(int32_t(uint32_t(parities >> 32))),
                                          _mm512_load_si512(reinterpret_cast<const void *>(long_code_bit_bytes_[1])));
    const __m512i folded = _mm512_ternarylogic_epi32(low, _mm512_load_si512(reinterpret_cast<const void *>(long_code_bit_bytes_[0])), high, 0x6a);
    bits = _cvtmask16_u32(_mm512_test_epi32_mask(_mm512_popcnt_epi32(folded), _mm512_set1_epi32(1)));
    return kept;
  }
#endif
  bool probe_reference(const Level &level, const Code &code, uint32_t &bits) const {
    uint64_t lanes[8], words[8];
    state_lanes(code, level.seed, lanes);
    const uint64_t h = line_hash(level, code);
    const uint8_t *line = line_of(level, h);
    mask_words(lanes, words);
    const auto *mask = reinterpret_cast<const uint8_t *>(words);
    uint64_t t_bits;
    std::memcpy(&t_bits, line + kTOffset, 8);
    uint32_t result = 0;
    for (unsigned k = 0; k < max_code_length_; ++k) {
      unsigned parity = unsigned(std::popcount(t_bits & t_word(words) & t_byte_masks_[k]));
      for (unsigned b = 0; b < plane_width_[k] / 8; ++b)
        parity += unsigned(std::popcount(unsigned(line[plane_offset_[k] + b] & mask[b])));
      result |= (parity & 1u) << k;
    }
    bits = result;
    return tag_of(h) >= line[kThresholdOffset];
  }

  [[gnu::noinline, gnu::cold]] uint32_t look_up_bumped(Code code) const {
    for (size_t l = 1; l < levels_.size(); ++l) {
      uint32_t bits;
      if (probe(levels_[l], code, bits)) return decode_table_[bits & code_mask_];
    }
    return look_up_fallback(code);
  }
  uint32_t look_up_fallback(const Code &code) const {
    const auto it = std::lower_bound(fallback_codes_.begin(), fallback_codes_.end(), code);
    if (it != fallback_codes_.end() && *it == code) return fallback_labels_[size_t(it - fallback_codes_.begin())];
    return decode_table_[0];
  }

  static constexpr uint16_t kNone = 0xFFFF;

  template<unsigned kRowWords>
  struct LineSystem {
    static constexpr unsigned kRows = 64 * kRowWords;
    static constexpr unsigned kColumns = 448 + 64 + 16;
    alignas(64) uint64_t column[kRowWords][kColumns];
    alignas(64) uint64_t mask_word[kMaskQwords][kRows];
    alignas(64) uint64_t t_mask[kRows];
    alignas(64) uint64_t codeword[kRows];
    alignas(64) uint64_t t_part[kRows];
    uint16_t pivot_row[kPlaneRegionBits];
    uint16_t pivot_column[kRows];
    uint8_t code_length[kRows];
    alignas(64) uint16_t solution[kPlaneRegionBits + 64];
  };

  struct LineWorkspace {
    const Code *codes = nullptr;
    const uint16_t *labels = nullptr;
    const uint8_t *tags = nullptr;
    std::vector<std::array<uint64_t, 8>> words;
    std::vector<uint32_t> group_end, group_bits;
    std::vector<uint16_t> rows;
    std::tuple<std::unique_ptr<LineSystem<1>>, std::unique_ptr<LineSystem<2>>, std::unique_ptr<LineSystem<3>>,
               std::unique_ptr<LineSystem<4>>, std::unique_ptr<LineSystem<5>>, std::unique_ptr<LineSystem<6>>,
               std::unique_ptr<LineSystem<7>>, std::unique_ptr<LineSystem<8>>>
        systems;
#if defined(AB_PER_PLANE)
    template<unsigned kRowWords>
    using PlaneSystems = std::array<std::unique_ptr<LineSystem<kRowWords>>, kMaxCodeLength>;
    std::tuple<PlaneSystems<1>, PlaneSystems<2>, PlaneSystems<3>, PlaneSystems<4>, PlaneSystems<5>, PlaneSystems<6>,
               PlaneSystems<7>, PlaneSystems<8>>
        plane_systems;
#endif
  };
  template<unsigned kRowWords>
  static LineSystem<kRowWords> &line_system(LineWorkspace &ws) {
    auto &system = std::get<kRowWords - 1>(ws.systems);
    if (!system) system.reset(new LineSystem<kRowWords>);
    return *system;
  }

  template<unsigned kRowWords>
  bool solve_rows(LineSystem<kRowWords> &sys, const LineWorkspace &line, unsigned rows, uint8_t *out, const Build &build) const {
    const unsigned width0 = plane_width_[0], code_bits = max_code_length_;
    const unsigned mask_qwords = (width0 + 63) / 64;
    const unsigned t_col = width0, codeword_col = width0 + (kShared ? 64 : 0);
    const unsigned column_count = (codeword_col + code_bits + 7) & ~7u;
    for (unsigned i = 0; i < 64 * kRowWords; ++i) {
      if (i < rows) {
        const uint16_t key = line.rows[i];
        const auto &words = line.words[key];
        for (unsigned b = 0; b < mask_qwords; ++b)
          sys.mask_word[b][i] = width0 >= 64 * (b + 1) ? words[b] : words[b] & ((uint64_t(1) << (width0 - 64 * b)) - 1);
        sys.t_mask[i] = t_word(words.data());
        sys.codeword[i] = build.codeword[line.labels[key]];
        sys.code_length[i] = uint8_t(build.code_length[line.labels[key]]);
      } else {
        for (unsigned b = 0; b < mask_qwords; ++b) sys.mask_word[b][i] = 0;
        sys.t_mask[i] = 0;
        sys.codeword[i] = 0;
      }
    }
    alignas(64) uint64_t scratch[64];
    for (unsigned q = 0; q < kRowWords; ++q) {
      for (unsigned b = 0; b < mask_qwords; ++b) detail::transpose64(sys.mask_word[b] + 64 * q, sys.column[q] + 64 * b);
      if (kShared) {
        detail::transpose64(sys.t_mask + 64 * q, scratch);
        std::memcpy(sys.column[q] + t_col, scratch, 64 * 8);
      }
      detail::transpose64(sys.codeword + 64 * q, scratch);
      std::memcpy(sys.column[q] + codeword_col, scratch, code_bits * 8);
      for (unsigned c = codeword_col + code_bits; c < column_count; ++c) sys.column[q][c] = 0;
    }

    uint64_t free_rows[kRowWords];
    for (unsigned q = 0; q < kRowWords; ++q)
      free_rows[q] = rows >= 64 * (q + 1) ? ~uint64_t(0) : rows > 64 * q ? (~uint64_t(0) >> (64 - (rows - 64 * q))) : 0;
    for (unsigned c = 0; c < width0; ++c) {
      uint64_t candidates[kRowWords];
      unsigned first_word = kRowWords;
      for (unsigned q = kRowWords; q-- > 0;) {
        candidates[q] = sys.column[q][c] & free_rows[q];
        if (candidates[q]) first_word = q;
      }
      if (first_word == kRowWords) {
        sys.pivot_row[c] = kNone;
        continue;
      }
      const unsigned pivot = 64 * first_word + unsigned(std::countr_zero(candidates[first_word]));
      sys.pivot_row[c] = uint16_t(pivot);
      free_rows[first_word] &= ~(uint64_t(1) << (pivot & 63));
      candidates[first_word] &= candidates[first_word] - 1;
      uint64_t any = 0;
      for (unsigned q = 0; q < kRowWords; ++q) any |= candidates[q];
      if (!any) continue;
#if defined(__AVX512F__)
      const __m512i pivot_bit = _mm512_set1_epi64(int64_t(uint64_t(1) << (pivot & 63)));
      __m512i clear[kRowWords];
      for (unsigned q = 0; q < kRowWords; ++q) clear[q] = _mm512_set1_epi64(int64_t(candidates[q]));
      const uint64_t *pivot_word = sys.column[first_word];
      for (unsigned k = c & ~7u; k < column_count; k += 8) {
        const __mmask8 in_pivot = _mm512_test_epi64_mask(_mm512_load_si512(reinterpret_cast<const void *>(pivot_word + k)), pivot_bit);
        if (!in_pivot) continue;
        for (unsigned q = 0; q < kRowWords; ++q) {
          if (!candidates[q]) continue;
          const __m512i v = _mm512_load_si512(reinterpret_cast<const void *>(sys.column[q] + k));
          _mm512_store_si512(reinterpret_cast<void *>(sys.column[q] + k), _mm512_mask_xor_epi64(v, in_pivot, v, clear[q]));
        }
      }
#else
      for (unsigned k = c; k < column_count; ++k)
        if (sys.column[first_word][k] >> (pivot & 63) & 1)
          for (unsigned q = 0; q < kRowWords; ++q) sys.column[q][k] ^= candidates[q];
#endif
    }

    for (unsigned i = 0; i < rows; ++i) sys.pivot_column[i] = kNone;
    for (unsigned c = 0; c < width0; ++c)
      if (sys.pivot_row[c] != kNone) sys.pivot_column[sys.pivot_row[c]] = uint16_t(c);
    for (unsigned q = 0; q < kRowWords; ++q) {
      if (kShared) {
        std::memcpy(scratch, sys.column[q] + t_col, 64 * 8);
        detail::transpose64(scratch, sys.t_part + 64 * q);
      } else {
        std::memset(sys.t_part + 64 * q, 0, 64 * 8);
      }
    }

    uint64_t t_pivot_row[64], t_pivots = 0;
    uint8_t t_pivot_rhs[64];
    for (unsigned i = 0; i < rows; ++i) {
      const unsigned first_plane = sys.pivot_column[i] == kNone ? 0u : build.planes_wider_than[sys.pivot_column[i]];
      for (unsigned k = first_plane; k < sys.code_length[i]; ++k) {
        uint64_t row = sys.t_part[i] & t_byte_masks_[k];
        unsigned rhs = unsigned(sys.column[i >> 6][codeword_col + k] >> (i & 63)) & 1u;
        for (;;) {
          if (!row) {
            if (rhs) return false;
            break;
          }
          const unsigned c = unsigned(std::countr_zero(row));
          if (!(t_pivots >> c & 1)) {
            t_pivot_row[c] = row;
            t_pivot_rhs[c] = uint8_t(rhs);
            t_pivots |= uint64_t(1) << c;
            break;
          }
          row ^= t_pivot_row[c];
          rhs ^= t_pivot_rhs[c];
        }
      }
    }
    uint64_t t_bits = 0;
    for (int c = 63; c >= 0; --c)
      if (t_pivots >> c & 1)
        t_bits |= uint64_t((t_pivot_rhs[c] ^ unsigned(std::popcount(t_pivot_row[c] & t_bits))) & 1u) << c;

    for (unsigned k = 0; k < code_bits; ++k) {
      const uint64_t used = t_bits & t_byte_masks_[k];
      for (unsigned q = 0; q < kRowWords; ++q) {
        uint64_t sum = 0;
        for (uint64_t b = kShared ? used : 0; b; b &= b - 1) sum ^= sys.column[q][t_col + unsigned(std::countr_zero(b))];
        sys.column[q][codeword_col + k] ^= sum;
      }
    }

    std::memset(sys.solution, 0, sizeof sys.solution);
#if defined(__AVX512F__)
    const __mmask8 lanes_lo = __mmask8(code_bits >= 8 ? 0xFF : (1u << code_bits) - 1);
    const __mmask8 lanes_hi = __mmask8(code_bits > 8 ? (1u << (code_bits - 8)) - 1 : 0);
    __m512i rhs_lo[kRowWords], rhs_hi[kRowWords];
    for (unsigned q = 0; q < kRowWords; ++q) {
      rhs_lo[q] = _mm512_maskz_loadu_epi64(lanes_lo, sys.column[q] + codeword_col);
      rhs_hi[q] = _mm512_maskz_loadu_epi64(lanes_hi, sys.column[q] + codeword_col + 8);
    }
    for (int c = int(width0) - 1; c >= 0; --c) {
      const unsigned pivot = sys.pivot_row[c];
      if (pivot == kNone) continue;
      const unsigned planes = std::min<unsigned>(build.planes_wider_than[c], sys.code_length[pivot]);
      const unsigned in_planes = (1u << planes) - 1;
      const __m512i pivot_bit = _mm512_set1_epi64(int64_t(uint64_t(1) << (pivot & 63)));
      const __mmask8 set_lo = __mmask8(_mm512_test_epi64_mask(rhs_lo[pivot >> 6], pivot_bit) & in_planes);
      const __mmask8 set_hi = lanes_hi ? __mmask8(_mm512_test_epi64_mask(rhs_hi[pivot >> 6], pivot_bit) & (in_planes >> 8)) : __mmask8(0);
      if (!(set_lo | set_hi)) continue;
      sys.solution[c] = uint16_t(set_lo | (unsigned(set_hi) << 8));
      for (unsigned q = 0; q < kRowWords; ++q) {
        const __m512i column_word = _mm512_set1_epi64(int64_t(sys.column[q][c]));
        rhs_lo[q] = _mm512_mask_xor_epi64(rhs_lo[q], set_lo, rhs_lo[q], column_word);
        if (lanes_hi) rhs_hi[q] = _mm512_mask_xor_epi64(rhs_hi[q], set_hi, rhs_hi[q], column_word);
      }
    }
#else
    uint64_t rhs[kRowWords][16] = {};
    for (unsigned q = 0; q < kRowWords; ++q)
      for (unsigned k = 0; k < code_bits; ++k) rhs[q][k] = sys.column[q][codeword_col + k];
    for (int c = int(width0) - 1; c >= 0; --c) {
      const unsigned pivot = sys.pivot_row[c];
      if (pivot == kNone) continue;
      const unsigned planes = std::min<unsigned>(build.planes_wider_than[c], sys.code_length[pivot]);
      unsigned set = 0;
      for (unsigned k = 0; k < planes; ++k) set |= unsigned(rhs[pivot >> 6][k] >> (pivot & 63) & 1) << k;
      sys.solution[c] = uint16_t(set);
      for (unsigned k = 0; k < planes; ++k)
        if (set >> k & 1)
          for (unsigned q = 0; q < kRowWords; ++q) rhs[q][k] ^= sys.column[q][c];
    }
#endif

    for (unsigned k = 0; k < code_bits; ++k)
      for (unsigned b = 0; b < plane_width_[k] / 8; ++b) {
#if defined(__BMI2__)
        uint64_t first4, last4;
        std::memcpy(&first4, sys.solution + 8 * b, 8);
        std::memcpy(&last4, sys.solution + 8 * b + 4, 8);
        const uint64_t plane_k = UINT64_C(0x0001000100010001) << k;
        out[plane_offset_[k] + b] = uint8_t(_pext_u64(first4, plane_k) | (_pext_u64(last4, plane_k) << 4));
#else
        unsigned byte = 0;
        for (unsigned j = 0; j < 8; ++j) byte |= unsigned(sys.solution[8 * b + j] >> k & 1) << j;
        out[plane_offset_[k] + b] = uint8_t(byte);
#endif
      }
    if (kShared) std::memcpy(out + kTOffset, &t_bits, 8);
    return true;
  }

  bool solve_line(LineWorkspace &line, unsigned rows, uint8_t *out, const Build &build) const {
    return solve_line_any(line, rows, out, build);
  }
  bool solve_line_any(LineWorkspace &line, unsigned rows, uint8_t *out, const Build &build) const {
#if defined(AB_PER_PLANE)
    switch ((rows + 63) / 64) {
      case 0:
      case 1: return solve_rows_per_plane<1>(line, rows, out, build);
      case 2: return solve_rows_per_plane<2>(line, rows, out, build);
      case 3: return solve_rows_per_plane<3>(line, rows, out, build);
      case 4: return solve_rows_per_plane<4>(line, rows, out, build);
      case 5: return solve_rows_per_plane<5>(line, rows, out, build);
      case 6: return solve_rows_per_plane<6>(line, rows, out, build);
      case 7: return solve_rows_per_plane<7>(line, rows, out, build);
      default: return solve_rows_per_plane<8>(line, rows, out, build);
    }
#endif
    switch ((rows + 63) / 64) {
      case 0:
      case 1: return solve_rows(line_system<1>(line), line, rows, out, build);
      case 2: return solve_rows(line_system<2>(line), line, rows, out, build);
      case 3: return solve_rows(line_system<3>(line), line, rows, out, build);
      case 4: return solve_rows(line_system<4>(line), line, rows, out, build);
      case 5: return solve_rows(line_system<5>(line), line, rows, out, build);
      case 6: return solve_rows(line_system<6>(line), line, rows, out, build);
      case 7: return solve_rows(line_system<7>(line), line, rows, out, build);
      default: return solve_rows(line_system<8>(line), line, rows, out, build);
    }
  }

#if defined(AB_PER_PLANE)
  template<unsigned kRowWords>
  static LineSystem<kRowWords> &plane_system(LineWorkspace &ws, unsigned k) {
    auto &system = std::get<kRowWords - 1>(ws.plane_systems)[k];
    if (!system) system.reset(new LineSystem<kRowWords>);
    return *system;
  }

  template<unsigned kRowWords>
  bool solve_rows_per_plane(LineWorkspace &line, unsigned rows, uint8_t *out, const Build &build) const {
    const unsigned code_bits = max_code_length_;
    uint64_t t_pivot_row[64], t_pivots = 0;
    uint8_t t_pivot_rhs[64];
    unsigned plane_rows[kMaxCodeLength] = {};
    alignas(64) uint64_t scratch[64];
    for (unsigned k = 0; k < code_bits; ++k) {
      unsigned r = 0;
      while (r < rows && build.code_length[line.labels[line.rows[r]]] > k) ++r;
      plane_rows[k] = r;
      if (!r) continue;
      LineSystem<kRowWords> &sys = plane_system<kRowWords>(line, k);
      const unsigned width = plane_width_[k];
      const unsigned row_words = (r + 63) / 64, mask_qwords = (width + 63) / 64;
      const unsigned t_col = width, codeword_col = width + 64;
      const unsigned column_count = (codeword_col + 1 + 7) & ~7u;
      for (unsigned i = 0; i < 64 * row_words; ++i) {
        if (i < r) {
          const uint16_t key = line.rows[i];
          const auto &words = line.words[key];
          for (unsigned b = 0; b < mask_qwords; ++b)
            sys.mask_word[b][i] = width >= 64 * (b + 1) ? words[b] : words[b] & ((uint64_t(1) << (width - 64 * b)) - 1);
          sys.t_mask[i] = t_word(words.data());
          sys.codeword[i] = build.codeword[line.labels[key]] >> k & 1;
        } else {
          for (unsigned b = 0; b < mask_qwords; ++b) sys.mask_word[b][i] = 0;
          sys.t_mask[i] = 0;
          sys.codeword[i] = 0;
        }
      }
      for (unsigned q = 0; q < row_words; ++q) {
        for (unsigned b = 0; b < mask_qwords; ++b) detail::transpose64(sys.mask_word[b] + 64 * q, sys.column[q] + 64 * b);
        detail::transpose64(sys.t_mask + 64 * q, scratch);
        std::memcpy(sys.column[q] + t_col, scratch, 64 * 8);
        detail::transpose64(sys.codeword + 64 * q, scratch);
        sys.column[q][codeword_col] = scratch[0];
        for (unsigned c = codeword_col + 1; c < column_count; ++c) sys.column[q][c] = 0;
      }
      uint64_t free_rows[kRowWords];
      for (unsigned q = 0; q < kRowWords; ++q)
        free_rows[q] = r >= 64 * (q + 1) ? ~uint64_t(0) : r > 64 * q ? (~uint64_t(0) >> (64 - (r - 64 * q))) : 0;
      for (unsigned c = 0; c < width; ++c) {
        uint64_t candidates[kRowWords];
        unsigned first_word = kRowWords;
        for (unsigned q = kRowWords; q-- > 0;) {
          candidates[q] = sys.column[q][c] & free_rows[q];
          if (candidates[q]) first_word = q;
        }
        if (first_word == kRowWords) {
          sys.pivot_row[c] = kNone;
          continue;
        }
        const unsigned pivot = 64 * first_word + unsigned(std::countr_zero(candidates[first_word]));
        sys.pivot_row[c] = uint16_t(pivot);
        free_rows[first_word] &= ~(uint64_t(1) << (pivot & 63));
        candidates[first_word] &= candidates[first_word] - 1;
        uint64_t any = 0;
        for (unsigned q = 0; q < kRowWords; ++q) any |= candidates[q];
        if (!any) continue;
#if defined(__AVX512F__)
        const __m512i pivot_bit = _mm512_set1_epi64(int64_t(uint64_t(1) << (pivot & 63)));
        __m512i clear[kRowWords];
        for (unsigned q = 0; q < kRowWords; ++q) clear[q] = _mm512_set1_epi64(int64_t(candidates[q]));
        const uint64_t *pivot_word = sys.column[first_word];
        for (unsigned kk = c & ~7u; kk < column_count; kk += 8) {
          const __mmask8 in_pivot = _mm512_test_epi64_mask(_mm512_load_si512(reinterpret_cast<const void *>(pivot_word + kk)), pivot_bit);
          if (!in_pivot) continue;
          for (unsigned q = 0; q < kRowWords; ++q) {
            if (!candidates[q]) continue;
            const __m512i v = _mm512_load_si512(reinterpret_cast<const void *>(sys.column[q] + kk));
            _mm512_store_si512(reinterpret_cast<void *>(sys.column[q] + kk), _mm512_mask_xor_epi64(v, in_pivot, v, clear[q]));
          }
        }
#else
        for (unsigned kk = c; kk < column_count; ++kk)
          if (sys.column[first_word][kk] >> (pivot & 63) & 1)
            for (unsigned q = 0; q < kRowWords; ++q) sys.column[q][kk] ^= candidates[q];
#endif
      }
      for (unsigned i = 0; i < r; ++i) sys.pivot_column[i] = kNone;
      for (unsigned c = 0; c < width; ++c)
        if (sys.pivot_row[c] != kNone) sys.pivot_column[sys.pivot_row[c]] = uint16_t(c);
      for (unsigned q = 0; q < row_words; ++q) {
        std::memcpy(scratch, sys.column[q] + t_col, 64 * 8);
        detail::transpose64(scratch, sys.t_part + 64 * q);
      }
      for (unsigned i = 0; i < r; ++i) {
        if (sys.pivot_column[i] != kNone) continue;
        uint64_t row = sys.t_part[i] & t_byte_masks_[k];
        unsigned rhs = unsigned(sys.column[i >> 6][codeword_col] >> (i & 63)) & 1u;
        for (;;) {
          if (!row) {
            if (rhs) return false;
            break;
          }
          const unsigned c = unsigned(std::countr_zero(row));
          if (!(t_pivots >> c & 1)) {
            t_pivot_row[c] = row;
            t_pivot_rhs[c] = uint8_t(rhs);
            t_pivots |= uint64_t(1) << c;
            break;
          }
          row ^= t_pivot_row[c];
          rhs ^= t_pivot_rhs[c];
        }
      }
    }
    uint64_t t_bits = 0;
    for (int c = 63; c >= 0; --c)
      if (t_pivots >> c & 1)
        t_bits |= uint64_t((t_pivot_rhs[c] ^ unsigned(std::popcount(t_pivot_row[c] & t_bits))) & 1u) << c;
    for (unsigned k = 0; k < code_bits; ++k) {
      const unsigned width = plane_width_[k];
      std::memset(out + plane_offset_[k], 0, width / 8);
      const unsigned r = plane_rows[k];
      if (!r) continue;
      LineSystem<kRowWords> &sys = plane_system<kRowWords>(line, k);
      const unsigned row_words = (r + 63) / 64, t_col = width, codeword_col = width + 64;
      uint64_t rhs[kRowWords] = {};
      const uint64_t used = t_bits & t_byte_masks_[k];
      for (unsigned q = 0; q < row_words; ++q) {
        uint64_t sum = 0;
        for (uint64_t b = used; b; b &= b - 1) sum ^= sys.column[q][t_col + unsigned(std::countr_zero(b))];
        rhs[q] = sys.column[q][codeword_col] ^ sum;
      }
      for (int c = int(width) - 1; c >= 0; --c) {
        const unsigned pivot = sys.pivot_row[c];
        if (pivot == kNone || !(rhs[pivot >> 6] >> (pivot & 63) & 1)) continue;
        out[plane_offset_[k] + unsigned(c) / 8] |= uint8_t(1u << (unsigned(c) & 7));
        for (unsigned q = 0; q < row_words; ++q) rhs[q] ^= sys.column[q][c];
      }
    }
    std::memcpy(out + kTOffset, &t_bits, 8);
    return true;
  }
#endif

  static constexpr uint64_t kChunkKeys = 1 << 15;

  struct ChunkKeys {
    static constexpr size_t kSegmentKeys = 1024;
    struct Segment {
      Code codes[kSegmentKeys];
      uint16_t labels[kSegmentKeys];
    };
    std::vector<std::unique_ptr<Segment>> segments;
    size_t size = 0;
    void push(const Code &code, uint16_t label) {
      const size_t at = size++ % kSegmentKeys;
      if (at == 0) segments.emplace_back(new Segment);
      segments.back()->codes[at] = code;
      segments.back()->labels[at] = label;
    }
    const Code &code(size_t i) const { return segments[i / kSegmentKeys]->codes[i % kSegmentKeys]; }
    uint16_t label(size_t i) const { return segments[i / kSegmentKeys]->labels[i % kSegmentKeys]; }
  };

  bool build_chunk(const Level &level, ChunkKeys &keys, uint64_t lo, uint64_t hi, const Build &build,
                  std::vector<Entry> &bumped, uint64_t &stored_bits, uint64_t &solves) const {
    LineWorkspace ws;

    const size_t n = keys.size;
    std::vector<uint64_t> key_line(n);
    std::vector<uint8_t> key_tag(n);
    std::vector<uint32_t> rank_first(257, 0);
    std::vector<uint32_t> line_first(hi - lo + 1, 0);
    for (size_t i = 0; i < n; ++i) {
      const uint64_t h = line_hash(level, keys.code(i));
      key_line[i] = line_index(level, h);
      key_tag[i] = uint8_t(tag_of(h));
      ++rank_first[256 - key_tag[i]];
      ++line_first[key_line[i] - lo + 1];
    }
    for (unsigned r = 0; r < 256; ++r) rank_first[r + 1] += rank_first[r];
    for (uint64_t i = 0; i < hi - lo; ++i) line_first[i + 1] += line_first[i];
    std::vector<uint32_t> by_tag(n);
    for (uint32_t i = 0; i < n; ++i) by_tag[rank_first[255 - key_tag[i]]++] = i;
    std::vector<Code> codes(n);
    std::vector<uint16_t> labels(n);
    std::vector<uint8_t> tags(n);
    {
      std::vector<uint32_t> next(line_first.begin(), line_first.end() - 1);
      for (const uint32_t i : by_tag) {
        const uint32_t at = next[key_line[i] - lo]++;
        codes[at] = keys.code(i);
        labels[at] = keys.label(i);
        tags[at] = key_tag[i];
      }
    }
    keys = {};
    for (uint64_t line = lo; line < hi; ++line) {
      const uint32_t first = line_first[line - lo];
      const uint32_t count = line_first[line - lo + 1] - first;
      if (!count) continue;
      ws.codes = codes.data() + first;
      ws.labels = labels.data() + first;
      ws.tags = tags.data() + first;

      ws.group_end.clear();
      ws.group_bits.clear();
      for (uint32_t i = 0; i < count;) {
        uint32_t j = i, bits = 0;
        while (j < count && ws.tags[j] == ws.tags[i]) bits += build.code_length[ws.labels[j++]];
        ws.group_end.push_back(j);
        ws.group_bits.push_back(bits);
        i = j;
      }
      size_t groups = 0;
      for (uint32_t sum = 0; groups < ws.group_end.size() && sum + ws.group_bits[groups] <= kSolutionBits - build.margin; ++groups)
        sum += ws.group_bits[groups];
      const uint32_t candidates = groups ? ws.group_end[groups - 1] : 0;
      ws.words.resize(candidates);
      for (uint32_t i = 0; i < candidates; ++i) key_state(ws.codes[i], level, ws.words[i].data());

      unsigned position[kMaxCodeLength + 2] = {};
      for (uint32_t i = 0; i < candidates; ++i) ++position[kMaxCodeLength - build.code_length[ws.labels[i]] + 1];
      for (unsigned l = 1; l < kMaxCodeLength + 2; ++l) position[l] += position[l - 1];
      ws.rows.resize(candidates);
      for (uint32_t i = 0; i < candidates; ++i) ws.rows[position[kMaxCodeLength - build.code_length[ws.labels[i]]]++] = uint16_t(i);
      uint8_t *out = level.table.data + (line << 6);
      uint32_t kept = candidates;
      for (;;) {
        if (!kept) {
          std::memset(out, 0, kThresholdOffset);
          break;
        }
        ++solves;
        if (solve_line(ws, kept, out, build)) break;
        --groups;
        kept = groups ? ws.group_end[groups - 1] : 0;
        std::erase_if(ws.rows, [kept](uint16_t row) { return row >= kept; });
      }
      unsigned threshold = 0;
      if (kept < count) {
        const unsigned top_bumped_tag = ws.tags[kept];
        if (top_bumped_tag == 255) return false;
        threshold = top_bumped_tag + 1;
        for (uint32_t r = kept; r < count; ++r) bumped.push_back({ws.codes[r], ws.labels[r]});
      }
      for (uint32_t r = 0; r < kept; ++r) stored_bits += build.code_length[ws.labels[r]];
      out[kThresholdOffset] = uint8_t(threshold);
    }
    return true;
  }

  template<class Task>
  static void parallel_chunks(unsigned threads, size_t chunks, Task &&task) {
    const unsigned workers = unsigned(std::min<size_t>(threads, chunks));
    if (workers <= 1) {
      for (size_t c = 0; c < chunks; ++c) task(c);
      return;
    }
    std::atomic<size_t> next{0};
    const auto work = [&] {
      for (size_t c; (c = next.fetch_add(1)) < chunks;) task(c);
    };
    std::vector<std::thread> pool;
    for (unsigned w = 1; w < workers; ++w) pool.emplace_back(work);
    work();
    for (auto &t : pool) t.join();
  }

  template<class ForEachKey>
  std::vector<Entry> build_level(const ForEachKey &for_each_key, uint64_t key_count, uint64_t code_bits, unsigned level_index,
                                uint64_t seed, double load, const Build &build, BuildReport &stats) {
    for (uint64_t attempt = 0; attempt < 64; ++attempt) {
      const uint64_t level_seed =
          detail::mix(seed ^ (UINT64_C(0x4d65657052656769) + level_index * UINT64_C(0x9e3779b97f4a7c15)) ^ (attempt << 48));
      std::vector<Entry> bumped;
      if (try_build_level(for_each_key, key_count, code_bits, level_seed, level_index, load, build, stats, bumped)) return bumped;
    }
    throw std::runtime_error("Nabu: could not build a level");
  }

  template<class ForEachKey>
  bool try_build_level(const ForEachKey &for_each_key, uint64_t key_count, uint64_t code_bits, uint64_t level_seed, unsigned level_index,
                     double load, const Build &build, BuildReport &stats, std::vector<Entry> &bumped) {
    Level level;
    level.seed = level_seed;
    level.route_factor = level_index == 0 ? (UINT64_C(1) << 32) :
        (detail::mix(level_seed ^ UINT64_C(0x805a57654f4304c3)) | UINT64_C(0x8000000000000001));
    set_input(level);
    level.lines = std::max<uint64_t>(1, uint64_t(std::ceil(double(code_bits) / (load * kSolutionBits))));
    level.table = detail::AlignedLines(level.lines);

    const uint64_t chunk_lines = std::max<uint64_t>(1, level.lines * kChunkKeys / std::max<uint64_t>(1, key_count));
    const unsigned chunk_shift = unsigned(std::bit_width(chunk_lines)) - 1;
    const size_t chunks = size_t(((level.lines - 1) >> chunk_shift) + 1);
    std::vector<ChunkKeys> chunk_keys(chunks);
    for_each_key([&](const Code &code, uint16_t label) {
      chunk_keys[line_index(level, line_hash(level, code)) >> chunk_shift].push(code, label);
    });
    std::vector<std::vector<Entry>> chunk_bumped(chunks);
    std::vector<uint64_t> chunk_stored(chunks, 0), chunk_solves(chunks, 0);
    std::atomic<bool> ok{true};
    parallel_chunks(build.threads, chunks, [&](size_t c) {
      if (!ok.load(std::memory_order_relaxed)) return;
      const uint64_t lo = uint64_t(c) << chunk_shift, hi = std::min(level.lines, lo + (uint64_t(1) << chunk_shift));
      if (!build_chunk(level, chunk_keys[c], lo, hi, build, chunk_bumped[c], chunk_stored[c], chunk_solves[c])) ok = false;
    });
    if (!ok) return false;
    LevelStat stat;
    for (size_t c = 0; c < chunks; ++c) {
      stat.bumped += chunk_bumped[c].size();
      stat.stored_bits += chunk_stored[c];
      stat.solves += chunk_solves[c];
    }
    bumped.reserve(stat.bumped);
    for (const auto &chunk : chunk_bumped) bumped.insert(bumped.end(), chunk.begin(), chunk.end());
    stat.keys = key_count;
    stat.lines = level.lines;
    stat.bits = code_bits;
    stats.levels.push_back(stat);
    levels_.push_back(std::move(level));
    return true;
  }
};
}
