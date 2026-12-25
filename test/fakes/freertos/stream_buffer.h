#pragma once
#include <algorithm>
#include <cstring>
#include <deque>

#include "FreeRTOS.h"

namespace fake {
struct StreamBuffer {
  size_t capacity;
  std::deque<uint8_t> bytes;
};
inline bool streamBufferFails = false;
inline int streamBuffers = 0;  // a létrehozott, de még nem törölt pufferek
}  // namespace fake

using StreamBufferHandle_t = fake::StreamBuffer*;

inline StreamBufferHandle_t xStreamBufferCreate(size_t capacity, size_t) {
  if (fake::streamBufferFails) return nullptr;
  fake::streamBuffers++;
  return new fake::StreamBuffer{capacity, {}};
}
inline void vStreamBufferDelete(StreamBufferHandle_t sb) {
  fake::streamBuffers--;
  delete sb;
}
inline size_t xStreamBufferBytesAvailable(StreamBufferHandle_t sb) { return sb->bytes.size(); }
inline BaseType_t xStreamBufferReset(StreamBufferHandle_t sb) { return sb->bytes.clear(), pdPASS; }
inline size_t xStreamBufferSend(StreamBufferHandle_t sb, const void* data, size_t size, TickType_t) {
  size_t count = std::min(size, sb->capacity - sb->bytes.size());
  const uint8_t* from = static_cast<const uint8_t*>(data);
  sb->bytes.insert(sb->bytes.end(), from, from + count);
  return count;
}
inline size_t xStreamBufferReceive(StreamBufferHandle_t sb, void* data, size_t size, TickType_t) {
  size_t count = std::min(size, sb->bytes.size());
  std::copy_n(sb->bytes.begin(), count, static_cast<uint8_t*>(data));
  sb->bytes.erase(sb->bytes.begin(), sb->bytes.begin() + count);
  return count;
}
