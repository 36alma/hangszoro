// src/Platform.cpp: ujjlenyomat, aláírás, véletlen. A minták szabványosak (FIPS 180-4, RFC 4231).
#include "Testing.h"

#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"

void setUp() { fake::resetBase(); }
void tearDown() {}

static std::string hex(const std::string& bytes) { return provision::hex(bytes); }

void test_sha256_matches_the_standard_samples() {
  CHECK_TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", hex(platform::sha256("")));
  CHECK_TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hex(platform::sha256("abc")));
  // több blokk, és pont a kitöltés határán lévő hossz
  CHECK_TEXT("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
             hex(platform::sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")));
  CHECK_TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
             hex(platform::sha256(std::string(1000000, 'a'))));
}

void test_sha1_matches_the_standard_samples() {
  CHECK_TEXT("da39a3ee5e6b4b0d3255bfef95601890afd80709", hex(platform::sha1("")));
  CHECK_TEXT("a9993e364706816aba3e25717850c26c9cd0d89d", hex(platform::sha1("abc")));
  CHECK_TEXT("84983e441c3bd26ebaae4aa1f95129e5e54670f1",
             hex(platform::sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")));
}

void test_hmac_matches_rfc4231() {
  CHECK_TEXT("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
             hex(platform::hmacSha256(std::string(20, '\x0b'), "Hi There")));
  CHECK_TEXT("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
             hex(platform::hmacSha256("Jefe", "what do ya want for nothing?")));
  // a blokknál hosszabb kulcs
  CHECK_TEXT("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
             hex(platform::hmacSha256(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First")));
}

void test_zero_bytes_are_ordinary_data() {
  const std::string data("a\0b", 3);
  TEST_ASSERT_EQUAL_size_t(32, platform::sha256(data).size());
  TEST_ASSERT_FALSE(platform::sha256(data) == platform::sha256("a"));
  TEST_ASSERT_FALSE(platform::hmacSha256(data, "x") == platform::hmacSha256("a", "x"));
}

void test_random_bytes_have_the_asked_length_and_differ() {
  TEST_ASSERT_EQUAL_size_t(0, platform::randomBytes(0).size());
  std::string first = platform::randomBytes(16), second = platform::randomBytes(16);
  TEST_ASSERT_EQUAL_size_t(16, first.size());
  TEST_ASSERT_FALSE(first == second);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_sha256_matches_the_standard_samples);
  RUN_TEST(test_sha1_matches_the_standard_samples);
  RUN_TEST(test_hmac_matches_rfc4231);
  RUN_TEST(test_zero_bytes_are_ordinary_data);
  RUN_TEST(test_random_bytes_have_the_asked_length_and_differ);
  return UNITY_END();
}
