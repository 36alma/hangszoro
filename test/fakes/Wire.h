#pragma once
#include <set>

#include "Arduino.h"

namespace fake {
struct I2c {
  std::set<uint8_t> devices;
  int sda = -1, scl = -1;
  uint32_t hz = 0;
  bool open = false;
};
inline I2c i2c;
}  // namespace fake

struct FakeWire {
  uint8_t address = 0;
  bool begin(int sda, int scl, uint32_t hz) {
    fake::i2c.sda = sda, fake::i2c.scl = scl, fake::i2c.hz = hz;
    return fake::i2c.open = true;
  }
  bool end() { return fake::i2c.open = false, true; }
  void beginTransmission(uint8_t to) { address = to; }
  uint8_t endTransmission() { return fake::i2c.devices.count(address) ? 0 : 2; }
};
inline FakeWire Wire;
