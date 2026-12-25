// src/DacTest.cpp (env:dactest): 441 Hz-es szinusz a DAC-ra, a tűk a config.json-ból.
#define HANGSZORO_SERIAL_LOG 1
#include "Testing.h"

#include "../../src/DacTest.cpp"

void setUp() {
  fake::resetBase();
  fake::i2s = fake::I2s();
  fake::files.clear();
  fake::mounts = true;
  out = nullptr;
  pos = 0;
  written = lastReportMs = 0;
}
void tearDown() {}

static void usesPins(int bck, int lrck, int din) {
  setup();
  const int expected[] = {bck, lrck, din}, actual[] = {fake::i2s.bck, fake::i2s.lrck, fake::i2s.din};
  TEST_ASSERT_EQUAL_INT_ARRAY(expected, actual, 3);
}

void test_pins_come_from_config_json() {
  fake::files["/config.json"] = "{\"i2s\":{\"bck\":4,\"lrck\":6,\"din\":5}}";
  usesPins(4, 6, 5);
  CHECK_HAS("BCK=4 LRCK=6 DIN=5, 44100 Hz, 441 Hz", fake::serialOut);
}

void test_default_pins_without_a_usable_config() {
  usesPins(15, 17, 16);
  CHECK_HAS("config.json not found", fake::serialOut);
  fake::files["/config.json"] = "{\"i2s\":";
  usesPins(15, 17, 16);
  fake::files["/config.json"] = "{\"i2s\":{\"bck\":\"4\",\"din\":7}}";
  usesPins(15, 17, 7);  // csak a hibás típusú mező marad alapértéken
  fake::mounts = false;
  usesPins(15, 17, 16);
  TEST_ASSERT_FALSE(fake::formatted);  // a teszt nem törölheti a hangszóró beállítását
}

void test_output_is_set_up_like_the_real_firmware() {
  setup();
  TEST_ASSERT_TRUE(fake::i2s.lsb && fake::i2s.running);
  TEST_ASSERT_EQUAL(44100, fake::i2s.rate);
  TEST_ASSERT_EQUAL(2, fake::i2s.channels);
}

void test_the_wave_is_a_clean_quarter_scale_sine() {
  setup();
  for (int i = 0; i < 300; i++) loop();
  TEST_ASSERT_EQUAL(300, fake::i2s.left.size());
  TEST_ASSERT_TRUE(fake::i2s.left == fake::i2s.right);
  int highest = 0, crossings = 0;
  for (int i = 0; i < 300; i++) {
    highest = std::max(highest, abs(fake::i2s.left[i]));
    TEST_ASSERT_EQUAL(fake::i2s.left[i % 100], fake::i2s.left[i]);  // kattanás nélkül ismétlődik
    if (i && fake::i2s.left[i - 1] < 0 && fake::i2s.left[i] >= 0) crossings++;
  }
  TEST_ASSERT_INT_WITHIN(2, 8191, highest);
  TEST_ASSERT_EQUAL(2, crossings);
}

void test_full_buffer_does_not_lose_a_sample() {
  setup();
  for (int i = 0; i < 10; i++) loop();
  fake::i2s.full = true;
  for (int i = 0; i < 5; i++) loop();
  fake::i2s.full = false;
  loop();
  TEST_ASSERT_EQUAL(table[10], fake::i2s.left[10]);
}

void test_report_every_five_seconds() {
  setup();
  fake::serialOut.clear();
  loop();
  fake::advance(4999);
  loop();
  CHECK_TEXT("", fake::serialOut);
  fake::advance(1);
  loop();
  CHECK_TEXT("[dactest] 3 samples / 5000 ms\n", fake::serialOut);
}

void test_failed_i2s_is_reported() {
  fake::i2s.beginFails = true;
  setup();
  CHECK_HAS("I2S start failed", fake::serialOut);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_pins_come_from_config_json);
  RUN_TEST(test_default_pins_without_a_usable_config);
  RUN_TEST(test_output_is_set_up_like_the_real_firmware);
  RUN_TEST(test_the_wave_is_a_clean_quarter_scale_sine);
  RUN_TEST(test_full_buffer_does_not_lose_a_sample);
  RUN_TEST(test_report_every_five_seconds);
  RUN_TEST(test_failed_i2s_is_reported);
  return UNITY_END();
}
