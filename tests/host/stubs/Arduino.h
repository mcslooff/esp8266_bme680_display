#pragma once
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

using std::isfinite;
inline uint32_t& hostMillis() {
  static uint32_t now = 0;
  return now;
}
inline uint32_t millis() { return hostMillis(); }
inline void delay(uint32_t ms) { hostMillis() += ms; }
inline void yield() {}

template <typename T>
T constrain(T value, T low, T high) {
  return std::min(high, std::max(low, value));
}

class String {
 public:
  static bool failNextReserve, failNextConcat;
  static std::vector<size_t> reserveSizes;
  String() = default;
  String(const char* value) : value_(value) {}
  String(const std::string& value) : value_(value) {}
  String(int value) : value_(std::to_string(value)) {}
  String(unsigned long value) : value_(std::to_string(value)) {}
  String(float value, int decimals) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(decimals) << value;
    value_ = out.str();
  }
  size_t length() const { return value_.size(); }
  String substring(unsigned int begin, unsigned int end) const {
    if (begin > end) std::swap(begin, end);
    if (begin >= value_.size()) return String();
    return value_.substr(begin, std::min<size_t>(end, value_.size()) - begin);
  }
  long toInt() const { return std::atol(value_.c_str()); }
  const char* c_str() const { return value_.c_str(); }
  char operator[](size_t index) const { return value_[index]; }
  bool reserve(size_t size) {
    reserveSizes.push_back(size);
    if (failNextReserve) {
      failNextReserve = false;
      return false;
    }
    value_.reserve(size);
    return true;
  }
  bool concat(const char* data, unsigned int length) {
    if (failNextConcat) {
      failNextConcat = false;
      value_.append(data, length / 2);
      return false;
    }
    value_.append(data, length);
    return true;
  }
  void trim() {
    const auto first = value_.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
      value_.clear();
      return;
    }
    value_ = value_.substr(first, value_.find_last_not_of(" \t\r\n") - first + 1);
  }
  String& operator+=(const String& other) {
    value_ += other.value_;
    return *this;
  }
  String& operator+=(char other) {
    value_ += other;
    return *this;
  }
  friend String operator+(String left, const String& right) { return left += right; }
  void replace(const char* from, const char* to) {
    size_t index = 0;
    while ((index = value_.find(from, index)) != std::string::npos) {
      value_.replace(index, std::string(from).size(), to);
      index += std::string(to).size();
    }
  }
  void toUpperCase() {
    for (char& c : value_) c = static_cast<char>(std::toupper(c));
  }

 private:
  std::string value_;
};

struct SerialStub {
  std::string output;
  void print(const char* text) { output += text; }
};
extern SerialStub Serial;
