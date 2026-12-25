#pragma once
// SHA-256 az mbedtls felületével (FIPS 180-4). A helyességét a test_platform szabványos mintái igazolják.

#include <cstddef>
#include <cstdint>
#include <cstring>

struct mbedtls_sha256_context {
  uint32_t state[8];
  uint64_t total;
  uint8_t block[64];
};

namespace fake {
inline uint32_t rotr(uint32_t x, int n) { return x >> n | x << (32 - n); }

inline void sha256Block(uint32_t* h, const uint8_t* p) {
  static const uint32_t k[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t w[64], v[8];
  for (int i = 0; i < 16; i++)
    w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
  for (int i = 16; i < 64; i++)
    w[i] = w[i - 16] + (rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] +
           (rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ w[i - 2] >> 10);
  memcpy(v, h, sizeof v);
  for (int i = 0; i < 64; i++) {
    uint32_t a = v[7] + (rotr(v[4], 6) ^ rotr(v[4], 11) ^ rotr(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
    uint32_t b = (rotr(v[0], 2) ^ rotr(v[0], 13) ^ rotr(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
    memmove(v + 1, v, 7 * sizeof v[0]);
    v[4] += a;
    v[0] = a + b;
  }
  for (int i = 0; i < 8; i++) h[i] += v[i];
}
}  // namespace fake

inline void mbedtls_sha256_init(mbedtls_sha256_context* c) { memset(c, 0, sizeof *c); }
inline void mbedtls_sha256_free(mbedtls_sha256_context*) {}
inline int mbedtls_sha256_starts(mbedtls_sha256_context* c, int) {
  static const uint32_t start[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  memcpy(c->state, start, sizeof start);
  c->total = 0;
  return 0;
}
inline int mbedtls_sha256_update(mbedtls_sha256_context* c, const unsigned char* data, size_t size) {
  for (size_t i = 0; i < size; i++) {
    c->block[c->total++ % 64] = data[i];
    if (c->total % 64 == 0) fake::sha256Block(c->state, c->block);
  }
  return 0;
}
inline int mbedtls_sha256_finish(mbedtls_sha256_context* c, unsigned char* out) {
  uint64_t bits = c->total * 8;
  const unsigned char one = 0x80, zero = 0;
  mbedtls_sha256_update(c, &one, 1);
  while (c->total % 64 != 56) mbedtls_sha256_update(c, &zero, 1);
  for (int i = 7; i >= 0; i--) {
    unsigned char byte = (unsigned char)(bits >> 8 * i);
    mbedtls_sha256_update(c, &byte, 1);
  }
  for (int i = 0; i < 32; i++) out[i] = (unsigned char)(c->state[i / 4] >> (24 - 8 * (i % 4)));
  return 0;
}
inline int mbedtls_sha256(const unsigned char* data, size_t size, unsigned char* out, int is224) {
  mbedtls_sha256_context c;
  mbedtls_sha256_init(&c);
  mbedtls_sha256_starts(&c, is224);
  mbedtls_sha256_update(&c, data, size);
  return mbedtls_sha256_finish(&c, out);
}
