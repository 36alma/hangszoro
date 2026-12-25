#pragma once
#include <functional>

#include "Arduino.h"

enum WStype_t {
  WStype_ERROR, WStype_DISCONNECTED, WStype_CONNECTED, WStype_TEXT, WStype_BIN, WStype_FRAGMENT_TEXT_START,
  WStype_FRAGMENT_BIN_START, WStype_FRAGMENT, WStype_FRAGMENT_FIN, WStype_PING, WStype_PONG
};

namespace fake {
struct WebSocket {
  std::string host, path, headers;
  uint16_t port = 0;
  int begins = 0, loops = 0, disconnects = 0;
  unsigned long interval = 0;
  bool connected = false;
};
inline WebSocket ws;
}  // namespace fake

class WebSocketsClient {
 public:
  using Callback = std::function<void(WStype_t, uint8_t*, size_t)>;
  void begin(const char* host, uint16_t port, const char* path) {
    fake::ws.host = host, fake::ws.port = port, fake::ws.path = path;
    fake::ws.begins++;
  }
  void loop() { fake::ws.loops++; }
  void onEvent(Callback callback) { callback_ = callback; }
  void setExtraHeaders(const char* headers) { fake::ws.headers = headers; }
  void setReconnectInterval(unsigned long ms) { fake::ws.interval = ms; }
  bool isConnected() { return fake::ws.connected; }
  void disconnect() {
    fake::ws.disconnects++;
    fake::ws.connected = false;
    if (callback_) callback_(WStype_DISCONNECTED, nullptr, 0);
  }

 private:
  Callback callback_;
};
