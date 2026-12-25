#pragma once
// Az Arduino-ESP32 magjának a firmware által használt része.

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Fake.h"
#include "WString.h"
#include "esp_err.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

using std::max;
using std::min;

#define DRAM_ATTR
#define IRAM_ATTR
#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif

constexpr int LOW = 0, HIGH = 1, INPUT_PULLUP = 5;

inline uint32_t millis() { return (uint32_t)fake::ms(); }
inline void delay(uint32_t ms) { fake::delay(ms); }
inline void pinMode(int pin, int mode) { fake::pinModes[pin] = mode; }
inline int digitalRead(int pin) { return fake::pins.count(pin) ? fake::pins[pin] : HIGH; }
inline bool psramFound() { return fake::psram; }
inline void* ps_malloc(size_t size) { return malloc(size); }
inline float temperatureRead() { return fake::temperature; }

struct FakeSerial {
  void begin(unsigned long baud) { fake::serialBaud = baud; }
  int available() { return (int)fake::serialIn.size(); }
  int read() {
    if (fake::serialIn.empty()) return -1;
    uint8_t c = fake::serialIn[0];
    fake::serialIn.erase(0, 1);
    return c;
  }
  void println(const char* text) { fake::serialOut += std::string(text) + "\n"; }
  void printf(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    fake::serialOut += text;
  }
  void flush() {}
};
inline FakeSerial Serial;

struct FakeEsp {
  const char* getChipModel() { return "ESP32-S3"; }
  uint32_t getFreeHeap() { return fake::heapInternal; }
};
inline FakeEsp ESP;

class IPAddress {
 public:
  IPAddress() = default;
  IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : value_{a, b, c, d} {}
  bool fromString(const char* text) {
    unsigned p[4];
    char rest;
    if (sscanf(text, "%u.%u.%u.%u%c", &p[0], &p[1], &p[2], &p[3], &rest) != 4) return false;
    for (unsigned part : p)
      if (part > 255) return false;
    for (int i = 0; i < 4; i++) value_[i] = (uint8_t)p[i];
    return true;
  }
  String toString() const {
    char text[16];
    snprintf(text, sizeof text, "%u.%u.%u.%u", value_[0], value_[1], value_[2], value_[3]);
    return text;
  }
  explicit operator bool() const { return value_[0] || value_[1] || value_[2] || value_[3]; }

 private:
  uint8_t value_[4] = {0, 0, 0, 0};
};
