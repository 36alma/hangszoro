#pragma once
#include "Fake.h"
// Ismételhető álvéletlen: a teszt mindig ugyanúgy fut.
inline uint32_t esp_random() {
  fake::randomSeed = fake::randomSeed * 1664525u + 1013904223u;
  return fake::randomSeed ^ fake::randomSeed >> 16;
}
inline void esp_fill_random(void* out, size_t size) {
  for (size_t i = 0; i < size; i++) static_cast<uint8_t*>(out)[i] = (uint8_t)(esp_random() >> 8);
}
