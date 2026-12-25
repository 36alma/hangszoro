#pragma once
// A hálózat a tesztekben: egy állítható Wi-Fi, egy HTTP-szerver (függvény) és az elküldött UDP-csomagok.

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Arduino.h"

namespace fake {
struct HttpRequest {
  std::string method, host, path, body;
  uint16_t port;
  std::map<std::string, std::string> headers;
};
struct HttpResponse {
  int status = 200;            // negatív: nem érhető el a szerver
  std::string body;
  int size = -1;               // a jelentett hossz; -1: a valódi
  bool stalls = false;         // a törzs után a kapcsolat nyitva marad, de több adat nem jön
};
inline std::function<HttpResponse(const HttpRequest&)> server;
inline std::vector<HttpRequest> requests;

struct Datagram {
  std::string to;
  uint16_t port;
  std::string data;
};
inline std::vector<Datagram> udpSent;
inline std::vector<std::string> udpInbox;
inline uint16_t udpPort = 0;   // 0: nincs nyitva

struct Wifi {
  bool connected = false;
  int rssi = -58, channel = 6;
  std::string bssid = "aa:bb:cc:dd:ee:ff", ip = "10.0.0.3", gateway = "10.0.0.1", broadcast = "10.0.0.255";
  // amit a firmware beállított
  std::vector<std::pair<std::string, std::string>> joins;
  std::string hostname, config;  // config: "ip gateway mask dns", vagy üres (DHCP)
  bool persistent = true, sleep = true, autoReconnect = false;
  int mode = 0, txPower = 0, disconnects = 0;
};
inline Wifi wifi;
inline int pings = 0;          // éppen futó átjáróping-munkamenetek

inline void resetNetwork() {
  server = nullptr;
  requests.clear();
  udpSent.clear();
  udpInbox.clear();
  udpPort = 0;
  wifi = Wifi();
}
}  // namespace fake
