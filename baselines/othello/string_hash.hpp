#pragma once
#include <string_view>
#include "candidates/othello_native/hash.h"

namespace othello_native {
template<> template<>
inline uint64_t* Hasher32<std::string_view>::getBase<std::string_view>(const std::string_view& key) const {
  return reinterpret_cast<uint64_t*>(const_cast<char*>(key.data()));
}
template<> template<>
inline uint16_t Hasher32<std::string_view>::getKeyByteLength<std::string_view>(const std::string_view& key) const {
  return uint16_t(key.size());
}
template<> template<>
inline uint64_t* Hasher64<std::string_view>::getBase<std::string_view>(const std::string_view& key) const {
  return reinterpret_cast<uint64_t*>(const_cast<char*>(key.data()));
}
template<> template<>
inline uint16_t Hasher64<std::string_view>::getKeyByteLength<std::string_view>(const std::string_view& key) const {
  return uint16_t(key.size());
}
}
