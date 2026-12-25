#pragma once
#include "FakeNetwork.h"

class NetworkUDP {
 public:
  uint8_t begin(uint16_t port) { return fake::udpPort = port, 1; }
  void stop() { fake::udpPort = 0; }
  int beginPacket(IPAddress to, uint16_t port) {
    packet_ = {to.toString().c_str(), port, ""};
    return 1;
  }
  size_t write(const uint8_t* data, size_t size) { return packet_.data.append(reinterpret_cast<const char*>(data), size), size; }
  int endPacket() { return fake::udpSent.push_back(packet_), 1; }
  int parsePacket() {
    if (fake::udpInbox.empty()) return 0;
    incoming_ = fake::udpInbox.front();
    fake::udpInbox.erase(fake::udpInbox.begin());
    return (int)incoming_.size();
  }
  int read(uint8_t* out, size_t size) {
    size_t count = std::min(size, incoming_.size());
    memcpy(out, incoming_.data(), count);
    return (int)count;
  }

 private:
  fake::Datagram packet_;
  std::string incoming_;
};
