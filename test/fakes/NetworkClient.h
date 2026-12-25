#pragma once
#include "FakeNetwork.h"

class NetworkClient {
 public:
  std::string data;
  bool open = false;
  int available() { return (int)std::min<size_t>(data.size(), 1460); }  // egy TCP-csomagnyi
  int read(uint8_t* out, size_t size) {
    size_t count = std::min<size_t>(size, available());
    memcpy(out, data.data(), count);
    data.erase(0, count);
    return (int)count;
  }
  uint8_t connected() { return open || !data.empty(); }
};
