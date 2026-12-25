#include "Provision.h"

namespace provision {
namespace {
constexpr size_t kBlock = 32;  // a HMAC-SHA256 kimenete

int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

int base64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

bool unbase64(const std::string& text, std::string& out) {
  if (text.size() % 4 != 0) return false;
  out.clear();
  for (size_t i = 0; i < text.size(); i += 4) {
    bool last = i + 4 == text.size();
    int padding = !last ? 0 : text[i + 3] != '=' ? 0 : text[i + 2] != '=' ? 1 : 2;
    uint32_t bits = 0;
    for (int k = 0; k < 4; k++) {
      int value = k >= 4 - padding ? 0 : base64Value(text[i + k]);
      if (value < 0) return false;
      bits = bits << 6 | (uint32_t)value;
    }
    for (int k = 0; k < 3 - padding; k++) out += (char)(bits >> (16 - 8 * k));
  }
  return true;
}

std::string keystream(const std::string& key, const std::string& nonce, size_t length) {
  std::string encryptKey = platform::hmacSha256(key, "enc|" + nonce), stream;
  for (uint32_t i = 0; stream.size() < length; i++) {
    const char counter[4] = {(char)(i >> 24), (char)(i >> 16), (char)(i >> 8), (char)i};
    stream += platform::hmacSha256(encryptKey, std::string(counter, sizeof counter));
  }
  return stream;
}

std::string text(JsonVariantConst value) { return value.is<const char*>() ? value.as<std::string>() : std::string(); }
}  // namespace

std::string hex(const std::string& bytes) {
  static const char* const kDigits = "0123456789abcdef";
  std::string out;
  for (unsigned char byte : bytes) {
    out += kDigits[byte >> 4];
    out += kDigits[byte & 15];
  }
  return out;
}

std::string unhex(const std::string& text) {
  std::string out;
  if (text.size() % 2) return out;
  for (size_t i = 0; i < text.size(); i += 2) {
    int high = nibble(text[i]), low = nibble(text[i + 1]);
    if (high < 0 || low < 0) return {};
    out += (char)(high << 4 | low);
  }
  return out;
}

std::string uuidFor(const std::string& mac) {
  // UUID v5 a szabványos DNS-névtérben
  static const char* const kDnsNamespace = "6ba7b8109dad11d180b400c04fd430c8";
  std::string id = platform::sha1(unhex(kDnsNamespace) + "csengetes-" + mac).substr(0, 16);
  id[6] = (char)((id[6] & 0x0f) | 0x50);
  id[8] = (char)((id[8] & 0x3f) | 0x80);
  std::string digits = hex(id);
  return digits.substr(0, 8) + "-" + digits.substr(8, 4) + "-" + digits.substr(12, 4) + "-" + digits.substr(16, 4) +
         "-" + digits.substr(20);
}

std::string deviceKey(const std::string& enrollKey, const std::string& uuid) {
  return platform::hmacSha256(enrollKey, "csengetes-device|" + uuid);
}

std::string sign(const std::string& key, std::initializer_list<std::string> parts) {
  std::string message;
  for (const std::string& part : parts) {
    if (&part != parts.begin()) message += '|';
    message += part;
  }
  return hex(platform::hmacSha256(key, message));
}

bool same(const std::string& a, const std::string& b) {
  unsigned char difference = a.size() == b.size() ? 0 : 1;
  for (size_t i = 0; i < a.size() && i < b.size(); i++) difference |= (unsigned char)(a[i] ^ b[i]);
  return difference == 0;
}

std::string proof(const Identity& me, const std::string& bootId) { return sign(me.key, {"keyed", me.uuid, bootId}); }

bool open(const Identity& me, const std::string& requestNonce, JsonObjectConst box, std::string& plain) {
  std::string nonce = text(box["n"]), cipher;
  if (!me.keyed() || !box["rev"].is<uint32_t>() || nonce.empty() || !unbase64(text(box["d"]), cipher)) return false;
  std::string head = "cfg|" + me.uuid + "|" + std::to_string(box["rev"].as<uint32_t>()) + "|" + requestNonce + "|";
  std::string expected = hex(platform::hmacSha256(platform::hmacSha256(me.key, "mac|" + nonce), head + cipher));
  if (!same(expected, text(box["m"]))) return false;
  std::string stream = keystream(me.key, nonce, cipher.size());
  plain = cipher;
  for (size_t i = 0; i < plain.size(); i++) plain[i] = (char)(plain[i] ^ stream[i]);
  return true;
}

std::string helpRequest(const Identity& me, const std::string& version, const std::string& reason, uint32_t rev,
                        const std::string& nonce) {
  JsonDocument request;
  request["v"] = 2;
  request["uuid"] = me.uuid;
  request["mac"] = me.mac;
  request["ver"] = version;
  request["reason"] = reason;
  request["rev"] = rev;
  request["nonce"] = nonce;
  request["sig"] = sign(me.key, {"hello", me.uuid, me.mac, version, reason, std::to_string(rev), nonce});
  std::string out;
  serializeJson(request, out);
  return out;
}

bool readReply(const Identity& me, const std::string& nonce, const std::string& datagram, JsonDocument& document,
               HelpReply& reply) {
  if (!me.keyed() || nonce.empty() || deserializeJson(document, datagram)) return false;
  reply.status = text(document["status"]);
  reply.host = text(document["host"]);
  reply.port = document["port"] | 0;
  std::string expected = sign(me.key, {"reply", nonce, reply.status, reply.host, std::to_string(reply.port),
                                       text(document["box"]["m"])});
  return text(document["nonce"]) == nonce && same(expected, text(document["sig"]));
}

bool readOffer(const Identity& me, JsonObjectConst update, Offer& offer) {
  Offer read{text(update["version"]), text(update["sha256"]), update["size"] | (uint32_t)0};
  if (!me.keyed() || !read.valid() ||
      !same(sign(me.key, {"fw", read.version, std::to_string(read.size), read.sha256}), text(update["sig"])))
    return false;
  offer = read;
  return true;
}

bool selfTest() {
  Identity sample{"aa:bb:cc:dd:ee:03", uuidFor("aa:bb:cc:dd:ee:03"), ""};
  if (sample.uuid != "3e8004d4-55af-5947-a36a-85a096b29e0c") return false;
  sample.key = deviceKey("minta-kulcs-csak-teszteleshez-0123456789", sample.uuid);
  JsonDocument box;
  box["rev"] = 1798000000u;
  box["n"] = "00112233445566778899aabbccddeeff";
  box["d"] = "pPP6ZVex4l1Sgi0EltXNmbKYU1ZcrZukBLcrUoIBS5e/Pny9YYbLaiDfKNJdb+S5+Mw3yllCG7EL/mBMN7wO";
  box["m"] = "7b4341c076bd1c2d4b115720af5c224e70d56b021e1a5b6382be22b757aa3390";
  std::string plain;
  return open(sample, "ffeeddccbbaa99887766554433221100", box.as<JsonObjectConst>(), plain) &&
         plain == "{\"ip\":\"172.16.125.3\",\"token\":\"minta-token\",\"ssid2\":\"Tartalék\"}" &&
         proof(sample, "9f3a1c02") == "9f92947bb00e6a7e19642ab8d9dc3929a4e2ac5234722863b64b57df6034dab1" &&
         sign(sample.key, {"hello", sample.uuid, sample.mac, "1.0.0", "expired", "7",
                           "ffeeddccbbaa99887766554433221100"}) ==
             "80da2ea45f7931c237ae0f25e10b77f4bec8933fa3a1e0c02d7b1f921057402c";
}
}  // namespace provision
