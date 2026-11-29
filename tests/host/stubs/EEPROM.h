#pragma once
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

class EEPROMClass {
 public:
  std::vector<uint8_t> persisted = std::vector<uint8_t>(4096, 0xff);
  std::vector<uint8_t> staged;
  bool failCommit = false;
  size_t commitCalls = 0;
  void begin(size_t size) {
    assert(size <= persisted.size());
    staged.assign(persisted.begin(), persisted.begin() + size);
  }
  template <typename T>
  T& get(size_t offset, T& value) const {
    assert(offset + sizeof(T) <= staged.size());
    std::memcpy(&value, staged.data() + offset, sizeof(T));
    return value;
  }
  template <typename T>
  const T& put(size_t offset, const T& value) {
    assert(offset + sizeof(T) <= staged.size());
    std::memcpy(staged.data() + offset, &value, sizeof(T));
    return value;
  }
  bool commit() {
    ++commitCalls;
    if (failCommit) return false;
    std::copy(staged.begin(), staged.end(), persisted.begin());
    return true;
  }
};

extern EEPROMClass EEPROM;
