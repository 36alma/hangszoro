// src/main.cpp ESP32-C3-on: egy mag, más tűk. A hibás tűkiosztás az első hangnál összeomlást okozna.
#define CONFIG_IDF_TARGET_ESP32C3 1
#include "../../src/main.cpp"
#include "MainWorld.h"

void setUp() {
  world::reset();
  fake::cores = 1;
}
void tearDown() {}

static void starts(int bck, int lrck, int din) {
  setup();
  const int expected[] = {bck, lrck, din}, actual[] = {fake::i2s.bck, fake::i2s.lrck, fake::i2s.din};
  TEST_ASSERT_EQUAL_INT_ARRAY(expected, actual, 3);
}

void test_c3_defaults() {
  starts(4, 6, 5);
  TEST_ASSERT_EQUAL(0, world::events.size());
}

void test_usable_pins_are_kept() {
  world::settings.bck = 0, world::settings.lrck = 10, world::settings.din = 21;
  starts(0, 10, 21);
  TEST_ASSERT_EQUAL(0, world::events.size());
}

void test_pins_of_an_s3_are_replaced() {
  const int wrong[][3] = {{15, 17, 16}, {4, 6, 11}, {-1, 6, 5}, {4, 19, 5}, {4, 6, 22}};
  for (auto& pins : wrong) {
    world::reset();
    world::settings.bck = pins[0], world::settings.lrck = pins[1], world::settings.din = pins[2];
    starts(4, 6, 5);
    TEST_ASSERT_TRUE(world::happened("error: hibás i2s tűk, az alapértékek élnek"));
  }
}

void test_prod_build_is_silent() {
  setup();
  CHECK_TEXT("", fake::serialOut);
  TEST_ASSERT_NULL(fake::task("display"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_c3_defaults);
  RUN_TEST(test_usable_pins_are_kept);
  RUN_TEST(test_pins_of_an_s3_are_replaced);
  RUN_TEST(test_prod_build_is_silent);
  return UNITY_END();
}
