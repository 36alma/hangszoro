#include "Platform.h"

#include <esp_random.h>
#include <mbedtls/md.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>

namespace {
const uint8_t* raw(const std::string& data) { return reinterpret_cast<const uint8_t*>(data.data()); }
}  // namespace

std::string platform::hmacSha256(const std::string& key, const std::string& message) {
  uint8_t out[32];
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), raw(key), key.size(), raw(message), message.size(), out);
  return std::string(reinterpret_cast<char*>(out), sizeof out);
}

std::string platform::sha256(const std::string& data) {
  uint8_t out[32];
  mbedtls_sha256(raw(data), data.size(), out, 0);
  return std::string(reinterpret_cast<char*>(out), sizeof out);
}

std::string platform::sha1(const std::string& data) {
  uint8_t out[20];
  mbedtls_sha1(raw(data), data.size(), out);
  return std::string(reinterpret_cast<char*>(out), sizeof out);
}

std::string platform::randomBytes(size_t count) {
  std::string out(count, '\0');
  esp_fill_random(&out[0], count);
  return out;
}
