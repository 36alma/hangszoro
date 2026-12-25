// src/main.cpp (ESP32-S3): CSGP csomagok -> puffer -> dekóder -> I2S, és a WebSocket-kapcsolat.
#define HANGSZORO_SERIAL_LOG 1
#include "../../src/main.cpp"
#include "MainWorld.h"

constexpr uint8_t kIdle = 0, kMusic = 1, kBell = 4;

static std::string packet(uint32_t seq, uint8_t status, const std::string& mp3Data) {
  std::string p = "CSGP";
  for (int shift : {24, 16, 8, 0}) p += (char)(seq >> shift);
  p += std::string(4, '\0');  // időbélyeg: a hangszóró nem használja
  p += (char)status;
  p += (char)(mp3Data.size() >> 8);
  p += (char)mp3Data.size();
  return p + mp3Data;
}
static void receive(const std::string& data) {
  onWsEvent(WStype_BIN, reinterpret_cast<uint8_t*>(const_cast<char*>(data.data())), data.size());
}
static void music(uint32_t seq, size_t bytes = 418) { receive(packet(seq, kMusic, std::string(bytes, 'm'))); }
static void text(const std::string& json) { onWsEvent(WStype_TEXT, reinterpret_cast<uint8_t*>(const_cast<char*>(json.c_str())), json.size()); }
static void disconnect(const std::string& reason) {
  onWsEvent(WStype_DISCONNECTED, reinterpret_cast<uint8_t*>(const_cast<char*>(reason.data())), reason.size());
}
static void decode(int loops) { fake::run(decoderTask, loops); }
static void network(int loops) { fake::run(wsTask, loops); }

static Record measured() {
  Record r;
  device::stream().take(device::now(), r);
  device::play().take(r);
  return r;
}

void setUp() {
  world::reset();
  setup();
  // a csomagkezelő belső jegyzete (static) az előző tesztből maradna
  receive(packet(0, kIdle, ""));
  haveSeq = false;
  flushReq = false;
  gStats.lost = 0;
}
void tearDown() {}

// ---------- indulás ----------

void test_setup_uses_the_configuration() {
  world::reset();
  world::settings.bck = 1, world::settings.lrck = 2, world::settings.din = 3, world::settings.lsb = 0;
  setup();
  TEST_ASSERT_EQUAL(1, fake::i2s.bck);
  TEST_ASSERT_EQUAL(2, fake::i2s.lrck);
  TEST_ASSERT_EQUAL(3, fake::i2s.din);
  TEST_ASSERT_FALSE(fake::i2s.lsb);
}

void test_setup_defaults() {
  TEST_ASSERT_EQUAL(15, fake::i2s.bck);
  TEST_ASSERT_EQUAL(17, fake::i2s.lrck);
  TEST_ASSERT_EQUAL(16, fake::i2s.din);
  TEST_ASSERT_TRUE(fake::i2s.lsb);
  TEST_ASSERT_EQUAL_FLOAT(0.5f, fake::i2s.gain);
  TEST_ASSERT_EQUAL_UINT32(32768, gStats.ringCap.load());
  TEST_ASSERT_EQUAL_size_t(32768, ring->capacity());
  TEST_ASSERT_TRUE(world::begun && world::started);
  TEST_ASSERT_EQUAL(0, world::events.size());
}

void test_decoder_has_its_own_core_and_the_highest_priority() {
  const fake::Task *decoder = fake::task("decoder"), *socket = fake::task("ws");
  TEST_ASSERT_TRUE(decoder && socket);
  TEST_ASSERT_EQUAL(1, decoder->core);
  TEST_ASSERT_EQUAL(0, socket->core);
  TEST_ASSERT_TRUE(decoder->priority > socket->priority);
  TEST_ASSERT_TRUE(socket->priority > 1);  // a küldő taszk (Device.cpp) prioritása 1
  TEST_ASSERT_EQUAL(2, world::watched.size());
}

void test_without_memory_it_still_reports_and_updates() {
  world::reset();
  fake::streamBufferFails = true;
  setup();
  TEST_ASSERT_TRUE(world::started);
  TEST_ASSERT_TRUE(world::happened("error: nincs memória a hangpuffernek"));
  TEST_ASSERT_EQUAL(0, fake::tasks.size());
}

void test_failed_task_is_reported() {
  world::reset();
  fake::taskFails = true;
  setup();
  TEST_ASSERT_TRUE(world::happened("error: nem indult el egy taszk"));
  TEST_ASSERT_EQUAL(0, world::watched.size());
}

// ---------- csomagok ----------

void test_mp3_data_lands_in_the_buffer() {
  receive(packet(7, kMusic, "abc"));
  receive(packet(8, kBell, "def"));
  char data[7] = "";
  TEST_ASSERT_EQUAL(6, ring->read(data, 6));
  CHECK_TEXT("abcdef", data);
  TEST_ASSERT_EQUAL(kBell, gStats.mixStatus.load());
  TEST_ASSERT_EQUAL_UINT32(0, gStats.malformed.load());
  TEST_ASSERT_EQUAL_UINT32(8, measured().lastSeq);
}

void test_malformed_packets_are_dropped() {
  std::string good = packet(1, kMusic, "abc"), wrongMagic = good;
  wrongMagic[3] = 'X';
  for (const std::string& bad : {std::string(), good.substr(0, 14), good.substr(0, good.size() - 1), good + "x", wrongMagic}) receive(bad);
  TEST_ASSERT_EQUAL_UINT32(5, gStats.malformed.load());
  TEST_ASSERT_EQUAL_UINT32(5, measured().malformed);
  TEST_ASSERT_EQUAL_size_t(0, ring->available());
}

void test_lost_packets_are_counted() {
  for (uint32_t seq : {10, 11, 14}) music(seq);
  TEST_ASSERT_EQUAL_UINT32(2, gStats.lost.load());
  music(12);  // késve érkezett: nem újabb veszteség
  music(15);
  TEST_ASSERT_EQUAL_UINT32(2, gStats.lost.load());
}

void test_sequence_number_wraps_around() {
  music(0xFFFFFFFE);
  music(0xFFFFFFFF);
  music(0);
  music(2);
  TEST_ASSERT_EQUAL_UINT32(1, gStats.lost.load());
}

void test_silence_flushes_once_and_is_not_buffered() {
  music(1);
  receive(packet(2, kIdle, std::string(418, 'c')));
  TEST_ASSERT_TRUE(flushReq);
  decode(1);
  TEST_ASSERT_EQUAL_size_t(0, ring->available());
  receive(packet(3, kIdle, std::string(418, 'c')));
  TEST_ASSERT_FALSE(flushReq);
  TEST_ASSERT_EQUAL_size_t(0, ring->available());
  music(4);
  TEST_ASSERT_EQUAL_size_t(418, ring->available());
}

void test_nothing_is_buffered_during_a_flush() {
  requestFlush();
  music(1);
  TEST_ASSERT_EQUAL_size_t(0, ring->available());
}

void test_overflow_starts_over() {
  uint32_t seq = 0;
  while (!flushReq) music(seq++, 1000);
  TEST_ASSERT_EQUAL_UINT32(33, seq);  // 32 KB után
  TEST_ASSERT_EQUAL_UINT32(1, gStats.dropped.load());
  TEST_ASSERT_TRUE(world::happened("overflow: a puffer megtelt"));
}

// ---------- kapcsolat ----------

void test_connects_with_the_token_to_the_configured_address() {
  fake::wifi.connected = true;
  network(1);
  CHECK_TEXT("10.0.0.5", fake::ws.host);
  TEST_ASSERT_EQUAL(8766, fake::ws.port);
  CHECK_TEXT("/api/mixer/stream", fake::ws.path);
  CHECK_TEXT("Authorization: Bearer titok", fake::ws.headers);
  TEST_ASSERT_EQUAL_UINT32(2000, fake::ws.interval);
  network(5);
  TEST_ASSERT_EQUAL(1, fake::ws.begins);
}

void test_without_a_token_no_header_is_sent() {
  world::settings.token.clear();
  fake::wifi.connected = true;
  network(1);
  CHECK_TEXT("", fake::ws.headers);
}

void test_without_wifi_the_socket_rests() {
  network(3);
  TEST_ASSERT_EQUAL(0, fake::ws.begins + fake::ws.loops);
  TEST_ASSERT_TRUE(flushReq);  // a régi hang nem szólhat tovább
}

void test_moved_server_is_followed() {
  fake::wifi.connected = fake::ws.connected = true;
  network(1);
  world::settings.host = "10.0.0.50";
  world::settings.port = 9000;
  world::serverVersion++;
  fake::ws.connected = true;
  network(1);
  CHECK_TEXT("10.0.0.50", fake::ws.host);
  TEST_ASSERT_EQUAL(9000, fake::ws.port);
  TEST_ASSERT_TRUE(fake::ws.disconnects >= 1);
}

void test_silent_connection_is_dropped_after_5_seconds() {
  fake::wifi.connected = true;
  network(1);
  fake::ws.connected = true;
  onWsEvent(WStype_CONNECTED, nullptr, 0);
  int before = fake::ws.disconnects;
  network(2400);  // 4,8 mp
  TEST_ASSERT_EQUAL(before, fake::ws.disconnects);
  receive(packet(1, kIdle, ""));  // csendben is jön csomag
  network(2400);
  TEST_ASSERT_EQUAL(before, fake::ws.disconnects);
  network(200);
  TEST_ASSERT_EQUAL(before + 1, fake::ws.disconnects);
}

void test_connection_state_is_shared() {
  disconnect("handshake failed: HTTP 403");
  disconnect("");
  TEST_ASSERT_EQUAL_UINT32(2, gStats.wsFailures.load());
  TEST_ASSERT_FALSE(gStats.wsConnected);
  CHECK_HAS("rejected: bad/expired token", fake::serialOut);
  onWsEvent(WStype_CONNECTED, nullptr, 0);
  TEST_ASSERT_EQUAL_UINT32(0, gStats.wsFailures.load());
  TEST_ASSERT_TRUE(gStats.wsConnected);
  TEST_ASSERT_TRUE(measured().connected);
}

void test_long_disconnect_reason_is_cut() {
  disconnect(std::string(500, 'x'));
  CHECK_HAS(std::string(95, 'x'), fake::serialOut);
  CHECK_LACKS(std::string(96, 'x'), fake::serialOut);
}

void test_rejected_device_tries_less_often() {
  world::rejected = true;
  disconnect("403");
  TEST_ASSERT_EQUAL_UINT32(30000, fake::ws.interval);
  world::rejected = false;
  onWsEvent(WStype_CONNECTED, nullptr, 0);
  TEST_ASSERT_EQUAL_UINT32(2000, fake::ws.interval);
}

void test_new_connection_starts_a_new_sequence() {
  music(100);
  onWsEvent(WStype_CONNECTED, nullptr, 0);
  TEST_ASSERT_TRUE(flushReq);
  music(5000);
  TEST_ASSERT_EQUAL_UINT32(0, gStats.lost.load());
}

void test_stream_info() {
  text("{\"bitrate_kbps\":192,\"session\":\"abc123\"}");
  TEST_ASSERT_EQUAL_UINT32(192, gStats.bitrateKbps.load());
  TEST_ASSERT_EQUAL_STRING("abc123", measured().session);
  text("nem json");
  text("{\"bitrate_kbps\":\"sok\"}");
  TEST_ASSERT_EQUAL_UINT32(192, gStats.bitrateKbps.load());
}

// ---------- lejátszás ----------

void test_playback_starts_after_the_prebuffer() {
  music(1, 6143);
  decode(1);
  TEST_ASSERT_FALSE(streaming);
  TEST_ASSERT_EQUAL(0, fake::i2s.left.size());
  music(2, 1);  // megvan a 6 KB
  decode(3);
  TEST_ASSERT_TRUE(streaming && fake::i2s.running);
  TEST_ASSERT_EQUAL(3 * 1152, fake::i2s.left.size());
  Record r = measured();
  TEST_ASSERT_TRUE(r.playing);
  TEST_ASSERT_EQUAL_UINT32(5000, r.decodeUsMax);
}

void test_underrun_waits_for_a_new_prebuffer() {
  music(1, 6200);
  decode(40);
  TEST_ASSERT_FALSE(streaming);
  TEST_ASSERT_EQUAL_UINT32(1, measured().underruns);
  size_t played = fake::i2s.left.size();
  TEST_ASSERT_EQUAL_size_t(6200 / 418 * 1152, played);
  music(2, 3000);
  decode(5);
  TEST_ASSERT_EQUAL_size_t(played, fake::i2s.left.size());
  music(3, 4000);
  decode(5);
  TEST_ASSERT_TRUE(streaming);
}

void test_flush_stops_the_sound_at_once() {
  music(1, 20000);
  decode(5);
  size_t played = fake::i2s.left.size();
  requestFlush();
  decode(5);
  TEST_ASSERT_FALSE(streaming || fake::i2s.running || flushReq);
  TEST_ASSERT_EQUAL_size_t(played, fake::i2s.left.size());
  TEST_ASSERT_EQUAL_size_t(0, ring->available());
  TEST_ASSERT_FALSE(measured().playing);
}

void test_stale_leftover_is_thrown_away() {
  music(1, 1000);
  decode(290);  // 1,45 mp
  TEST_ASSERT_EQUAL_size_t(1000, ring->available());
  decode(20);
  TEST_ASSERT_EQUAL_size_t(0, ring->available());
}

void test_decoder_failure_is_reported_and_retried() {
  fake::mp3.beginFails = true;
  music(1, 7000);
  decode(2);
  TEST_ASSERT_TRUE(world::happened("error: a dekóder nem indult el"));
  TEST_ASSERT_FALSE(streaming);
  fake::mp3.beginFails = false;
  decode(1);
  TEST_ASSERT_TRUE(streaming);
}

void test_only_real_decode_errors_count() {
  TEST_ASSERT_NOT_NULL(fake::mp3.status);
  fake::mp3.status(nullptr, 0x0001, "");  // a normál utántöltés jele
  TEST_ASSERT_EQUAL_UINT32(0, measured().decodeErrors);
  fake::mp3.status(nullptr, 0x0101, "");
  TEST_ASSERT_EQUAL_UINT32(1, measured().decodeErrors);
}

void test_fill_level_is_shared() {
  music(1, 5000);
  decode(1);
  TEST_ASSERT_EQUAL_UINT32(5000, gStats.ringUsed.load());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_setup_uses_the_configuration);
  RUN_TEST(test_setup_defaults);
  RUN_TEST(test_decoder_has_its_own_core_and_the_highest_priority);
  RUN_TEST(test_without_memory_it_still_reports_and_updates);
  RUN_TEST(test_failed_task_is_reported);
  RUN_TEST(test_mp3_data_lands_in_the_buffer);
  RUN_TEST(test_malformed_packets_are_dropped);
  RUN_TEST(test_lost_packets_are_counted);
  RUN_TEST(test_sequence_number_wraps_around);
  RUN_TEST(test_silence_flushes_once_and_is_not_buffered);
  RUN_TEST(test_nothing_is_buffered_during_a_flush);
  RUN_TEST(test_overflow_starts_over);
  RUN_TEST(test_connects_with_the_token_to_the_configured_address);
  RUN_TEST(test_without_a_token_no_header_is_sent);
  RUN_TEST(test_without_wifi_the_socket_rests);
  RUN_TEST(test_moved_server_is_followed);
  RUN_TEST(test_silent_connection_is_dropped_after_5_seconds);
  RUN_TEST(test_connection_state_is_shared);
  RUN_TEST(test_long_disconnect_reason_is_cut);
  RUN_TEST(test_rejected_device_tries_less_often);
  RUN_TEST(test_new_connection_starts_a_new_sequence);
  RUN_TEST(test_stream_info);
  RUN_TEST(test_playback_starts_after_the_prebuffer);
  RUN_TEST(test_underrun_waits_for_a_new_prebuffer);
  RUN_TEST(test_flush_stops_the_sound_at_once);
  RUN_TEST(test_stale_leftover_is_thrown_away);
  RUN_TEST(test_decoder_failure_is_reported_and_retried);
  RUN_TEST(test_only_real_decode_errors_count);
  RUN_TEST(test_fill_level_is_shared);
  return UNITY_END();
}
