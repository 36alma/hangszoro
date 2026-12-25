#pragma once
// A szerver oldala a tesztekhez: lezárt doboz, aláírt válasz és ajánlat (ESP32_PROTOKOLL 7., 9. és 10. pont).
// Előtte a Provision.cpp-t be kell fordítani.

#include <ArduinoJson.h>

#include <string>

#include "Provision.h"

namespace server {
constexpr const char* kEnrollKey = "minta-kulcs-csak-teszteleshez-0123456789";
constexpr const char* kMac = "aa:bb:cc:dd:ee:03";

inline Identity speaker() {
  Identity me{kMac, provision::uuidFor(kMac), ""};
  me.key = provision::deviceKey(kEnrollKey, me.uuid);
  return me;
}

inline std::string base64(const std::string& bytes) {
  static const char* const kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (size_t i = 0; i < bytes.size(); i += 3) {
    uint32_t bits = 0;
    for (size_t k = 0; k < 3; k++) bits = bits << 8 | (i + k < bytes.size() ? (uint8_t)bytes[i + k] : 0);
    for (size_t k = 0; k < 4; k++) out += i + k <= bytes.size() ? kDigits[bits >> (18 - 6 * k) & 63] : '=';
  }
  return out;
}

// `requestNonce`: telemetriánál üres, UDP-nél a hangszóró kérésének nonce-a.
inline std::string box(const Identity& to, uint32_t rev, const std::string& plain, const std::string& requestNonce = "") {
  const std::string nonce = "00112233445566778899aabbccddeeff";
  std::string cipher = plain, key = platform::hmacSha256(to.key, "enc|" + nonce);
  for (size_t i = 0; i < cipher.size(); i++) {
    uint32_t n = (uint32_t)(i / 32);
    const char counter[4] = {(char)(n >> 24), (char)(n >> 16), (char)(n >> 8), (char)n};
    cipher[i] = (char)(cipher[i] ^ platform::hmacSha256(key, std::string(counter, 4))[i % 32]);
  }
  std::string mac = provision::hex(platform::hmacSha256(
      platform::hmacSha256(to.key, "mac|" + nonce),
      "cfg|" + to.uuid + "|" + std::to_string(rev) + "|" + requestNonce + "|" + cipher));
  return "{\"rev\":" + std::to_string(rev) + ",\"n\":\"" + nonce + "\",\"d\":\"" + base64(cipher) + "\",\"m\":\"" + mac + "\"}";
}

inline std::string field(const std::string& json, const char* name) {
  JsonDocument document;
  deserializeJson(document, json);
  return document[name] | "";
}

// Válasz egy segítségkérésre; a `sealed` a box() eredménye, vagy üres.
inline std::string reply(const Identity& to, const std::string& nonce, const std::string& status, const std::string& host,
                         int port, const std::string& sealed = "") {
  std::string mac = sealed.empty() ? "" : field(sealed, "m");
  return "{\"v\":2,\"nonce\":\"" + nonce + "\",\"status\":\"" + status + "\",\"host\":\"" + host +
         "\",\"port\":" + std::to_string(port) + (sealed.empty() ? "" : ",\"box\":" + sealed) + ",\"sig\":\"" +
         provision::sign(to.key, {"reply", nonce, status, host, std::to_string(port), mac}) + "\"}";
}

inline std::string offer(const Identity& to, const std::string& version, uint32_t size, const std::string& sha256) {
  return "{\"version\":\"" + version + "\",\"size\":" + std::to_string(size) + ",\"sha256\":\"" + sha256 + "\",\"sig\":\"" +
         provision::sign(to.key, {"fw", version, std::to_string(size), sha256}) + "\"}";
}
}  // namespace server
