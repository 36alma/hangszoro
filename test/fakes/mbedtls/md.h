#pragma once
// HMAC-SHA256 az mbedtls felületével (RFC 2104).

#include <string>

#include "sha256.h"

enum mbedtls_md_type_t { MBEDTLS_MD_SHA256 = 9 };
struct mbedtls_md_info_t {};
inline const mbedtls_md_info_t* mbedtls_md_info_from_type(mbedtls_md_type_t) {
  static const mbedtls_md_info_t info;
  return &info;
}
inline int mbedtls_md_hmac(const mbedtls_md_info_t*, const unsigned char* key, size_t keySize, const unsigned char* data,
                           size_t size, unsigned char* out) {
  unsigned char block[64] = {0}, inner[32], pad[64];
  if (keySize > sizeof block)
    mbedtls_sha256(key, keySize, block, 0);
  else if (keySize)
    memcpy(block, key, keySize);
  mbedtls_sha256_context c;
  mbedtls_sha256_starts(&c, 0);
  for (int i = 0; i < 64; i++) pad[i] = block[i] ^ 0x36;
  mbedtls_sha256_update(&c, pad, sizeof pad);
  mbedtls_sha256_update(&c, data, size);
  mbedtls_sha256_finish(&c, inner);
  mbedtls_sha256_starts(&c, 0);
  for (int i = 0; i < 64; i++) pad[i] = block[i] ^ 0x5c;
  mbedtls_sha256_update(&c, pad, sizeof pad);
  mbedtls_sha256_update(&c, inner, sizeof inner);
  return mbedtls_sha256_finish(&c, out);
}
