// src/Stats.h és Stats.cpp: I2S-kimenet, amely közben szintet és kihagyást mér.
#include <new>

#include "Testing.h"

#include "../../src/Stats.cpp"

static TapOutput* output;

static void play(int16_t left, int16_t right, int count = 1) {
  for (int i = 0; i < count; i++) {
    int16_t sample[2] = {left, right};
    output->ConsumeSample(sample);
  }
}
// A driver ezt hívja, ha egy DMA-puffer új adat nélkül telt le.
static void dmaRanDry() {
  TEST_ASSERT_NOT_NULL(fake::i2sCallbacks.on_send_q_ovf);
  TEST_ASSERT_FALSE(fake::i2sCallbacks.on_send_q_ovf(nullptr, nullptr, nullptr));
}

void setUp() {
  fake::resetBase();
  fake::i2s = fake::I2s();
  new (&gStats) Stats();
  output = new TapOutput();
  TEST_ASSERT_TRUE(output->begin());
}
void tearDown() { delete output; }

void test_samples_pass_through_unchanged() {
  play(123, -456);
  TEST_ASSERT_EQUAL(1, fake::i2s.left.size());
  TEST_ASSERT_EQUAL(123, fake::i2s.left[0]);
  TEST_ASSERT_EQUAL(-456, fake::i2s.right[0]);
}

void test_peaks_keep_the_loudest_sample_per_channel() {
  play(100, -5);
  play(-300, 2);
  play(200, 0);
  TEST_ASSERT_EQUAL(300, gStats.peakL.load());
  TEST_ASSERT_EQUAL(5, gStats.peakR.load());
  play(-32768, 32767);  // a legkisebb érték ellentettje nem fér el 16 biten
  TEST_ASSERT_EQUAL(32768, gStats.peakL.load());
  TEST_ASSERT_EQUAL(32767, gStats.peakR.load());
}

void test_window_holds_the_last_mono_samples() {
  play(32767, 32767);  // az összegük sem csordulhat túl
  play(100, 300);
  TEST_ASSERT_EQUAL(32767, gStats.win[0]);
  TEST_ASSERT_EQUAL(200, gStats.win[1]);
  play(7, 7, kWinSize);
  TEST_ASSERT_EQUAL(7, gStats.win[0]);
  TEST_ASSERT_EQUAL_UINT32(kWinSize + 2, gStats.winPos.load());
}

void test_rate_channels_and_time_are_shared() {
  output->SetRate(44100);
  output->SetChannels(2);
  fake::advance(1234);
  play(0, 0);
  TEST_ASSERT_EQUAL_UINT32(44100, gStats.sampleRate.load());
  TEST_ASSERT_EQUAL_UINT32(2, gStats.channels.load());
  TEST_ASSERT_EQUAL_UINT32(1234, gStats.lastPcmMs.load());
  TEST_ASSERT_EQUAL(44100, fake::i2s.rate);  // a valódi kimenet is megkapja
  TEST_ASSERT_EQUAL(2, fake::i2s.channels);
}

void test_only_written_samples_are_counted() {
  play(1, 1, 3);
  fake::i2s.full = true;
  int16_t sample[2] = {1, 1};
  TEST_ASSERT_FALSE(output->ConsumeSample(sample));
  TEST_ASSERT_EQUAL_UINT32(3, output->samples);
}

void test_underruns_count_only_while_playing() {
  uint32_t before = TapOutput::underruns();
  dmaRanDry();  // még nem szólt semmi
  TEST_ASSERT_EQUAL_UINT32(before, TapOutput::underruns());
  play(1, 1);
  dmaRanDry();
  dmaRanDry();
  TEST_ASSERT_EQUAL_UINT32(before + 2, TapOutput::underruns());
  output->stop();
  dmaRanDry();  // a hang vége nem kihagyás
  TEST_ASSERT_EQUAL_UINT32(before + 2, TapOutput::underruns());
}

void test_watcher_is_attached_again_after_every_begin() {
  uint32_t before = TapOutput::underruns();
  output->stop();
  TEST_ASSERT_TRUE(output->begin());  // a könyvtár új csatornát nyit
  output->samples = 0;                // main.cpp nem nullázza, de a számláló körbefordulása ezt az állapotot adja
  play(1, 1);
  dmaRanDry();
  TEST_ASSERT_EQUAL_UINT32(before + 1, TapOutput::underruns());
}

void test_failed_begin_is_reported() {
  fake::i2s.beginFails = true;
  TEST_ASSERT_FALSE(output->begin());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_samples_pass_through_unchanged);
  RUN_TEST(test_peaks_keep_the_loudest_sample_per_channel);
  RUN_TEST(test_window_holds_the_last_mono_samples);
  RUN_TEST(test_rate_channels_and_time_are_shared);
  RUN_TEST(test_only_written_samples_are_counted);
  RUN_TEST(test_underruns_count_only_while_playing);
  RUN_TEST(test_watcher_is_attached_again_after_every_begin);
  RUN_TEST(test_failed_begin_is_reported);
  return UNITY_END();
}
