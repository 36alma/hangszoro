#pragma once
#include "Fake.h"
constexpr uint32_t MALLOC_CAP_INTERNAL = 1 << 11, MALLOC_CAP_SPIRAM = 1 << 10;
inline size_t heap_caps_get_minimum_free_size(uint32_t) { return fake::heapMinimum; }
inline size_t heap_caps_get_largest_free_block(uint32_t) { return fake::heapLargest; }
inline size_t heap_caps_get_free_size(uint32_t caps) {
  return caps & MALLOC_CAP_SPIRAM ? (fake::psram ? fake::heapPsram : 0) : fake::heapInternal;
}
