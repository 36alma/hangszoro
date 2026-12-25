// include/config_defaults.h: egy üres hangszóró alapértékei. A README 4. pontjának táblázata ugyanezt írja.
#include "Testing.h"

#include "../../src/DeviceConfig.cpp"
#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"

void setUp() {}
void tearDown() {}

void c3Pins(int& bck, int& lrck, int& din);  // c3.cpp

void test_every_default_reaches_the_settings() {
  Settings s = Settings::defaults();
  CHECK_TEXT("Hangszoro", s.name);
  CHECK_TEXT("hangszoro", s.hostname);
  CHECK_TEXT("192.168.1.10", s.host);
  TEST_ASSERT_EQUAL(8766, s.port);
  CHECK_TEXT("/api/mixer/stream", s.path);
  TEST_ASSERT_EQUAL(15, s.bck);
  TEST_ASSERT_EQUAL(17, s.lrck);
  TEST_ASSERT_EQUAL(16, s.din);
  TEST_ASSERT_EQUAL(1, s.lsb);
  TEST_ASSERT_EQUAL(8, s.sda);
  TEST_ASSERT_EQUAL(18, s.scl);
  TEST_ASSERT_EQUAL_UINT32(0, s.rev);
}

void test_no_secret_and_no_address_is_built_in() {
  // a kiadott .bin nyilvános: sem Wi-Fi-jelszó, sem token nem kerülhet bele
  Settings s = Settings::defaults();
  for (const std::string& text : {s.ssid, s.pass, s.ssid2, s.pass2, s.token, s.key, s.ip, s.mask, s.gateway, s.dns})
    CHECK_TEXT("", text);
  TEST_ASSERT_FALSE(s.usable());
}

void test_pins_do_not_collide() {
  Settings s = Settings::defaults();
  const int pins[] = {s.bck, s.lrck, s.din, s.sda, s.scl};
  for (int i = 0; i < 5; i++) {
    TEST_ASSERT_TRUE(pins[i] >= 0 && pins[i] <= 48);
    for (int k = 0; k < i; k++) TEST_ASSERT_NOT_EQUAL(pins[i], pins[k]);
  }
}

void test_c3_build_overrides_the_pins() {
  int bck, lrck, din;
  c3Pins(bck, lrck, din);
  TEST_ASSERT_EQUAL(4, bck);
  TEST_ASSERT_EQUAL(6, lrck);
  TEST_ASSERT_EQUAL(5, din);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_default_reaches_the_settings);
  RUN_TEST(test_no_secret_and_no_address_is_built_in);
  RUN_TEST(test_pins_do_not_collide);
  RUN_TEST(test_c3_build_overrides_the_pins);
  return UNITY_END();
}
