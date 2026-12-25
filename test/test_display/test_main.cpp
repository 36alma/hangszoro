// src/Display.cpp: az OLED debug kijelző (dev build).
#define HANGSZORO_SERIAL_LOG 1
#define HANGSZORO_OLED 1
#include <new>

#include "Testing.h"

#include "../../src/Display.cpp"
#include "FakeNetwork.h"

static std::string line(int row) { return fake::screen.line(lineY(row)); }
static void show(int which) {
  page = which;
  draw();
}

void setUp() {
  fake::resetBase();
  fake::resetNetwork();
  fake::screen = fake::Screen();
  fake::i2c = fake::I2c();
  fake::i2c.devices = {0x3C};
  new (&gStats) Stats();
  page = 0;
  histPos = 0;
  memset(hist, 0, sizeof hist);
  fake::advance(3661000);  // 1:01:01 óta fut
  TEST_ASSERT_TRUE(displayBegin(8, 18, "Díszterem", "10.0.0.3"));
}
void tearDown() {}

// ---------- segédfüggvények ----------

void test_accents_are_folded() {
  CHECK_TEXT("arvizturo tukorfurogep", asciiFold("árvíztűrő tükörfúrógép").c_str());
  CHECK_TEXT("ARVIZTURO TUKORFUROGEP", asciiFold("ÁRVÍZTŰRŐ TÜKÖRFÚRÓGÉP").c_str());
  CHECK_TEXT("a?b?c", asciiFold("a€b🔊c").c_str());
}

void test_rows_are_21_characters_wide() {
  CHECK_TEXT("bal              jobb", padBetween("bal", "jobb").c_str());
  CHECK_TEXT("nagyon hosszu ne -60d", padBetween("nagyon hosszu nev, ami nem fer ki", "-60d").c_str());
}

void test_decibels() {
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0, toDb(32768));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -6.02f, toDb(16384));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -99, toDb(0));
  TEST_ASSERT_EQUAL(0, dbToPx(-60, 84));
  TEST_ASSERT_EQUAL(0, dbToPx(-99, 84));
  TEST_ASSERT_EQUAL(42, dbToPx(-30, 84));
  TEST_ASSERT_EQUAL(84, dbToPx(0, 84));
  TEST_ASSERT_EQUAL(84, dbToPx(3, 84));
}

void test_times_and_rates() {
  CHECK_TEXT("0:00h", uptimeShort(59).c_str());
  CHECK_TEXT("27:46h", uptimeShort(100000).c_str());
  CHECK_TEXT("1:01:01", uptimeLong(3661).c_str());
  CHECK_TEXT("99:59:59", uptimeLong(359999).c_str());
  CHECK_TEXT("4d4h", uptimeLong(360000).c_str());
  CHECK_TEXT("-- kHz", rateText(0).c_str());
  CHECK_TEXT("44.1kHz", rateText(44100).c_str());
}

void test_spectrum_finds_the_right_band() {
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 100, bandFreq(0));
  TEST_ASSERT_FLOAT_WITHIN(20, 16000, bandFreq(kBands - 1));
  int16_t wave[kWinSize];
  for (int band : {8, 12, 18}) {
    for (size_t i = 0; i < kWinSize; i++) wave[i] = (int16_t)(16384 * sinf(2 * (float)PI * bandFreq(band) * i / 44100));
    int loudest = 0;
    for (int i = 1; i < kBands; i++)
      if (bandDb(wave, bandFreq(i), 44100) > bandDb(wave, bandFreq(loudest), 44100)) loudest = i;
    TEST_ASSERT_EQUAL(band, loudest);
    TEST_ASSERT_FLOAT_WITHIN(1, -6, bandDb(wave, bandFreq(band), 44100));
  }
  memset(wave, 0, sizeof wave);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, -99, bandDb(wave, 1000, 44100));
}

// ---------- oldalak ----------

void test_overview_without_wifi() {
  show(0);
  CHECK_TEXT("Diszterem     NO WIFI", line(0));
  CHECK_TEXT("10.0.0.3        WS:--", line(1));
  CHECK_HAS("NO DATA lost:0", line(5));
  CHECK_HAS("1:01h", line(5));
}

void test_overview_while_playing() {
  fake::wifi.connected = true;
  gStats.wsConnected = true;
  gStats.bitrateKbps = 128;
  gStats.sampleRate = 44100;
  gStats.channels = 1;
  gStats.ringCap = 32768;
  gStats.ringUsed = 16384;
  gStats.peakL = 16384;
  gStats.lastPcmMs = millis();
  gStats.mixStatus = 1;
  gStats.lost = 3;
  show(0);
  CHECK_TEXT("Diszterem      -58dBm", line(0));
  CHECK_TEXT("10.0.0.3        WS:OK", line(1));
  CHECK_TEXT("128k 44.1k MO buf 50%", line(2));
  CHECK_TEXT("L-6", line(3));
  CHECK_TEXT("R--", line(4));
  CHECK_HAS("MUSIC lost:3", line(5));
  TEST_ASSERT_EQUAL(0, gStats.peakL.load());  // minden rajzolás új szintet mér
}

void test_websocket_states() {
  fake::wifi.connected = true;
  CHECK_TEXT("WS:..", wsText().c_str());
  gStats.wsFailures = 3;
  CHECK_TEXT("WS:E3", wsText().c_str());
  gStats.wsConnected = true;
  CHECK_TEXT("WS:OK", wsText().c_str());
  fake::wifi.connected = false;
  CHECK_TEXT("WS:--", wsText().c_str());
}

void test_silence_differs_from_no_data() {
  gStats.lastPcmMs = millis();
  show(0);
  CHECK_HAS("SILENCE", line(5));
  fake::advance(1001);
  show(0);
  CHECK_HAS("NO DATA", line(5));
}

void test_sound_page_draws_the_spectrum() {
  show(1);
  CHECK_TEXT("HANG    -- kHz", line(0));
  TEST_ASSERT_EQUAL(0, fake::screen.filled(0, 10, 127, kSpecBottom));
  gStats.sampleRate = 44100;
  gStats.channels = 2;
  gStats.lastPcmMs = millis();
  for (size_t i = 0; i < kWinSize; i++) gStats.win[i] = (int16_t)(16384 * sinf(2 * (float)PI * bandFreq(10) * i / 44100));
  show(1);
  CHECK_TEXT("HANG    44.1kHz ST", line(0));
  int x = 10 * kCharW;
  TEST_ASSERT_TRUE(fake::screen.filled(x, 10, x + kSpecBarW - 1, kSpecBottom) > 150);
  TEST_ASSERT_EQUAL(0, fake::screen.filled(20 * kCharW, 10, 127, kSpecBottom));
}

void test_details_page_shows_the_counters() {
  gStats.wsFailures = 1, gStats.dropped = 2, gStats.malformed = 3, gStats.lost = 4;
  show(2);
  CHECK_TEXT("RESZLETEK", line(0));
  CHECK_TEXT("WiFi --", line(1));
  CHECK_TEXT("WS hibak: 1", line(2));
  CHECK_TEXT("drop 2 bad 3 lost 4", line(3));
  CHECK_TEXT("utolso csomag: -", line(4));
  CHECK_TEXT("heap 146k  up 1:01:01", line(5));
  gStats.lastRxMs = millis() - 2500;
  show(2);
  CHECK_TEXT("utolso csomag: 2.5s", line(4));
}

void test_buffer_page_shows_the_fill() {
  gStats.ringCap = 32768;
  gStats.ringUsed = 8192;
  gStats.bitrateKbps = 128;
  show(3);
  CHECK_HAS("BUFFER", line(0));
  CHECK_TEXT("25%", fake::screen.line(30));
  CHECK_TEXT("8.0/32k", fake::screen.line(40));
  CHECK_TEXT("512 ms hang", fake::screen.line(49));
  int quarter = fake::screen.filled(12, 11, 36, 59);
  gStats.ringUsed = 32768;
  show(3);
  TEST_ASSERT_TRUE(fake::screen.filled(12, 11, 36, 59) > 3 * quarter);
  CHECK_TEXT("100%", fake::screen.line(30));
}

void test_no_page_runs_off_the_screen() {
  fake::wifi.connected = true;
  fake::wifi.ip = fake::wifi.gateway = "255.255.255.255";
  fake::wifi.rssi = -100;
  gStats.wsFailures = 99999;
  gStats.bitrateKbps = 320, gStats.sampleRate = 48000, gStats.channels = 2;
  gStats.ringCap = 32768, gStats.ringUsed = 32767;  // 99%: a 100%-os áttekintő sor 22 karakter, ott a % jel már lelóg
  gStats.lastPcmMs = millis(), gStats.peakL = 32768, gStats.peakR = 32768;
  for (int which = 0; which < kPages; which++) {
    fake::screen.textOutside = fake::screen.pixelsOutside = 0;
    show(which);
    TEST_ASSERT_EQUAL_MESSAGE(0, fake::screen.textOutside, std::to_string(which).c_str());
    // a pufferoldal grafikonjának kerete jobbra és lent egy képponttal lelóg, ezt az U8g2 levágja
    if (which != 3) TEST_ASSERT_EQUAL_MESSAGE(0, fake::screen.pixelsOutside, std::to_string(which).c_str());
  }
}

// ---------- indulás, gomb ----------

void test_display_starts_on_the_configured_pins() {
  TEST_ASSERT_EQUAL(8, fake::i2c.sda);
  TEST_ASSERT_EQUAL(18, fake::i2c.scl);
  TEST_ASSERT_TRUE(fake::i2c.open);
  TEST_ASSERT_EQUAL(0x3C << 1, fake::screen.address);
  TEST_ASSERT_FALSE(fake::screen.powerSave);
  TEST_ASSERT_EQUAL(INPUT_PULLUP, fake::pinModes[0]);
  const fake::Task* started = fake::task("display");
  TEST_ASSERT_NOT_NULL(started);
  TEST_ASSERT_EQUAL(0, started->core);  // nem a dekóder magján
  TEST_ASSERT_EQUAL_UINT32(1, started->priority);
}

void test_other_address_is_found_too() {
  fake::i2c.devices = {0x3D};
  TEST_ASSERT_TRUE(displayBegin(8, 18, "x", "x"));
  TEST_ASSERT_EQUAL(0x3D << 1, fake::screen.address);
}

void test_missing_display_is_logged_and_harmless() {
  fake::tasks.clear();
  fake::i2c.devices = {0x50};
  TEST_ASSERT_FALSE(displayBegin(8, 18, "x", "x"));
  CHECK_HAS("no display at 0x3C/0x3D (SDA 8, SCL 18); I2C scan: 0x50", fake::serialOut);
  TEST_ASSERT_FALSE(fake::i2c.open);
  TEST_ASSERT_EQUAL(0, fake::tasks.size());
}

void test_task_failure_is_reported() {
  fake::taskFails = true;
  TEST_ASSERT_FALSE(displayBegin(8, 18, "x", "x"));
}

void test_boot_button_steps_through_the_pages() {
  // 100 ms nyomás, 100 ms szünet; az elején pergéssel
  uint64_t start = fake::ms() + 100;
  fake::onDelay = [start] {
    int64_t t = (int64_t)(fake::ms() - start);
    bool down = t >= 0 && t % 200 < 100;
    if (down && t % 200 == 10) down = false;  // pergés
    fake::pins[0] = down ? LOW : HIGH;
  };
  for (int expected : {1, 2, 3, 0, 1}) {
    fake::run(taskMain, 20);
    TEST_ASSERT_EQUAL(expected, page);
  }
}

void test_history_is_sampled_twice_a_second() {
  gStats.ringCap = 100;
  gStats.ringUsed = 40;
  fake::run(taskMain, 201);  // 2 mp
  TEST_ASSERT_UINT32_WITHIN(1, 5, histPos);
  TEST_ASSERT_EQUAL(40, hist[1]);
  TEST_ASSERT_INT_WITHIN(3, 20, fake::screen.frames);  // 10 kép másodpercenként
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_accents_are_folded);
  RUN_TEST(test_rows_are_21_characters_wide);
  RUN_TEST(test_decibels);
  RUN_TEST(test_times_and_rates);
  RUN_TEST(test_spectrum_finds_the_right_band);
  RUN_TEST(test_overview_without_wifi);
  RUN_TEST(test_overview_while_playing);
  RUN_TEST(test_websocket_states);
  RUN_TEST(test_silence_differs_from_no_data);
  RUN_TEST(test_sound_page_draws_the_spectrum);
  RUN_TEST(test_details_page_shows_the_counters);
  RUN_TEST(test_buffer_page_shows_the_fill);
  RUN_TEST(test_no_page_runs_off_the_screen);
  RUN_TEST(test_display_starts_on_the_configured_pins);
  RUN_TEST(test_other_address_is_found_too);
  RUN_TEST(test_missing_display_is_logged_and_harmless);
  RUN_TEST(test_task_failure_is_reported);
  RUN_TEST(test_boot_button_steps_through_the_pages);
  RUN_TEST(test_history_is_sampled_twice_a_second);
  return UNITY_END();
}
