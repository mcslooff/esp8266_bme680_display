#include <cassert>
#include "../../src/network/IPv4Parser.h"

void ipv4ParserTests() {
  struct ValidAddress {
    const char* text;
    uint8_t octets[4];
  };
  const ValidAddress valid[] = {
      {"0.0.0.0", {0, 0, 0, 0}},
      {"255.255.255.255", {255, 255, 255, 255}},
      {"192.168.1.42", {192, 168, 1, 42}},
      {"001.002.003.004", {1, 2, 3, 4}},
  };
  for (const auto& address : valid) {
    uint8_t out[4] = {99, 99, 99, 99};
    assert(parseIPv4(address.text, out));
    for (size_t i = 0; i < 4; ++i) assert(out[i] == address.octets[i]);
  }

  const char* invalid[] = {
      "",          ".1.2.3",    "1..2.3",    "1.2..3",    "1.2.3.",    "1",         "1.2.3",
      "1.2.3.4.5", "1.2.3.4.",  "a.2.3.4",   "1.2.3.4x",  "-1.2.3.4",  "+1.2.3.4",  " 1.2.3.4",
      "1.2.3.4 ",  "256.0.0.0", "0.256.0.0", "0.0.256.0", "0.0.0.256", "1.2.3.999",
  };
  for (const char* text : invalid) {
    uint8_t out[4] = {99, 99, 99, 99};
    assert(!parseIPv4(text, out));
    // Failure must not partially overwrite the caller's configured address.
    for (uint8_t octet : out) assert(octet == 99);
  }
}
