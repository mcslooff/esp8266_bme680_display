#pragma once
#include <Arduino.h>

static inline bool parseIPv4(const String& s, uint8_t out[4]) {
  int parts[4] = {0};
  int p = 0;
  size_t start = 0;
  for (size_t i = 0; i <= s.length(); ++i) {
    if (i == s.length() || s[i] == '.') {
      if (p >= 4 || i == start) return false;
      String part = s.substring(start, i);
      for (size_t k = 0; k < part.length(); ++k) {
        char c = part[k];
        if (c < '0' || c > '9') return false;
      }
      parts[p++] = part.toInt();
      start = i + 1;
    }
  }
  if (p != 4) return false;
  for (int i = 0; i < 4; i++)
    if (parts[i] < 0 || parts[i] > 255) return false;
  for (int i = 0; i < 4; i++) out[i] = (uint8_t)parts[i];
  return true;
}
