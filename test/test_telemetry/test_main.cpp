// src/Telemetry.cpp: mérések, események, köteg; a fogadás (StreamMeter) és a lejátszás (PlayMeter) számlálói.
#include <memory>
#include <vector>

#include "Testing.h"

#include "../../src/Telemetry.cpp"

static std::vector<Record> records;
static std::vector<Event> events;
static std::unique_ptr<Telemetry> telemetry;
static JsonDocument json;

static void create(size_t recordCapacity, size_t eventCapacity) {
  records.assign(recordCapacity, Record());
  events.assign(eventCapacity, Event());
  telemetry.reset(new Telemetry(records.data(), recordCapacity, events.data(), eventCapacity));
  telemetry->describe("1.0.0", "ESP32-S3", "poweron");
}
// A következő köteg, JSON-ként értelmezve.
static JsonDocument& batch(uint64_t now = 0, const std::string& hello = "") {
  std::string text = telemetry->batch("9f3a1c02", now, hello);
  TEST_ASSERT_FALSE_MESSAGE(deserializeJson(json, text), text.c_str());
  return json;
}
static void addRecords(int count) {
  for (int i = 0; i < count; i++) telemetry->add(Record());
}
static size_t reports() { return json["reports"].size(); }
static size_t eventCount() { return json["events"].size(); }

void setUp() { create(100, 50); }
void tearDown() {}

// ---------- köteg ----------

void test_empty_batch_is_a_valid_envelope() {
  TEST_ASSERT_TRUE(telemetry->empty());
  batch(123456789012ull);
  TEST_ASSERT_EQUAL(3, json["v"].as<int>());
  TEST_ASSERT_EQUAL_STRING("9f3a1c02", json["boot_id"]);
  TEST_ASSERT_TRUE(json["uptime_ms"].as<uint64_t>() == 123456789012ull);  // 49,7 nap után sem fordul körbe
  TEST_ASSERT_TRUE(json["hello"].isNull());
  TEST_ASSERT_EQUAL(0, reports() + eventCount());
}

void test_hello_is_sent_when_given() {
  TEST_ASSERT_EQUAL(1, batch(0, "{\"fw\":\"1.0.0\"}")["hello"].size());
}

void test_full_report_has_every_field() {
  Record r;
  r.uptimeMs = 5000000000ull, r.bytes = 6000000000ull, r.windowMs = 2000, r.fillMs = 1, r.capacityMs = 2, r.underruns = 3;
  r.drops = 4, r.fillMin = 5, r.fillMax = 6, r.underrunMs = 7, r.decodeErrors = 8, r.decodeUsMax = 9, r.i2sUnderruns = 10;
  r.connMs = 11, r.firstSeq = 12, r.lastSeq = 13, r.packets = 14, r.missed = 15, r.gapMax = 16, r.gapAvg = 17;
  r.gaps100 = 18, r.gaps500 = 19, r.connects = 20, r.malformed = 21, r.wsFailures = 22, r.channel = 23, r.disconnects = 24;
  r.lastReason = 25, r.gwRtt = 26, r.gwLost = 27, r.heapFree = 28, r.heapMin = 29, r.heapLargest = 30, r.psramFree = 31;
  r.rttMs = 32, r.stackFreeMin = 33, r.cpu0 = 34, r.cpu1 = 35, r.otaPct = 36, r.cfgRev = 37, r.tempC = 54.54f;
  r.rssi = -60, r.rssiMin = -70, r.playing = true, r.connected = true;
  strcpy(r.session, "a1b2c3d4");
  strcpy(r.bssid, "aa:bb:cc:dd:ee:ff");
  telemetry->add(r);
  JsonObject report = batch()["reports"][0];
  TEST_ASSERT_EQUAL(1, report["report_no"].as<int>());
  TEST_ASSERT_TRUE(report["uptime_ms"].as<uint64_t>() == 5000000000ull);
  TEST_ASSERT_TRUE(report["rx"]["bytes"].as<uint64_t>() == 6000000000ull);
  TEST_ASSERT_EQUAL(2000, report["window_ms"].as<int>());
  const struct { const char *group, *name; int value; } expected[] = {
      {"play", "fill_min_ms", 5}, {"play", "fill_max_ms", 6}, {"play", "underrun_ms", 7}, {"play", "decode_errors", 8},
      {"play", "decode_us_max", 9}, {"play", "i2s_underruns", 10}, {"rx", "conn_ms", 11}, {"rx", "first_seq", 12},
      {"rx", "last_seq", 13}, {"rx", "packets", 14}, {"rx", "missed", 15}, {"rx", "gap_max_ms", 16}, {"rx", "gap_avg_ms", 17},
      {"rx", "gaps_100ms", 18}, {"rx", "gaps_500ms", 19}, {"rx", "connects", 20}, {"rx", "malformed", 21},
      {"rx", "ws_failures", 22}, {"net", "channel", 23}, {"net", "disconnects", 24}, {"net", "last_disconnect_reason", 25},
      {"net", "gw_rtt_ms", 26}, {"net", "gw_lost", 27}, {"net", "rssi_dbm", -60}, {"net", "rssi_min_dbm", -70},
      {"sys", "heap_free", 28}, {"sys", "heap_min", 29}, {"sys", "heap_largest", 30}, {"sys", "psram_free", 31},
      {"sys", "rtt_ms", 32}, {"sys", "stack_free_min", 33}, {"sys", "cpu0_pct", 34}, {"sys", "cpu1_pct", 35},
      {"sys", "ota_pct", 36}, {"sys", "cfg_rev", 37}, {"sys", "backlog", 0}, {"sys", "report_failures", 0},
      {"sys", "reports_dropped", 0}, {"sys", "events_dropped", 0}};
  for (auto& e : expected) {
    TEST_ASSERT_TRUE_MESSAGE(report[e.group][e.name].is<int>(), e.name);
    TEST_ASSERT_EQUAL_MESSAGE(e.value, report[e.group][e.name].as<int>(), e.name);
  }
  const int top[] = {report["fill_ms"], report["capacity_ms"], report["underruns"], report["drops"]}, want[] = {1, 2, 3, 4};
  TEST_ASSERT_EQUAL_INT_ARRAY(want, top, 4);
  TEST_ASSERT_TRUE(report["play"]["playing"].as<bool>() && report["rx"]["connected"].as<bool>());
  TEST_ASSERT_EQUAL_STRING("a1b2c3d4", report["rx"]["session"]);
  TEST_ASSERT_EQUAL_STRING("aa:bb:cc:dd:ee:ff", report["net"]["bssid"]);
  TEST_ASSERT_EQUAL_STRING("wifi", report["net"]["link"]);
  TEST_ASSERT_EQUAL_STRING("1.0.0", report["sys"]["fw"]);
  TEST_ASSERT_EQUAL_STRING("ESP32-S3", report["sys"]["chip"]);
  TEST_ASSERT_EQUAL_STRING("poweron", report["sys"]["reset_reason"]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 54.5f, report["sys"]["temp_c"].as<float>());
}

void test_unmeasurable_fields_are_left_out() {
  // a szerver a -1-et vagy a 0-t helyettük valódi mérésnek venné, vagy az egész köteget elutasítaná
  Record r;
  r.connMs = 99;
  telemetry->add(r);
  JsonObject report = batch()["reports"][0];
  for (const char* name : {"fill_min_ms", "fill_max_ms", "decode_us_max"}) TEST_ASSERT_TRUE_MESSAGE(report["play"][name].isNull(), name);
  for (const char* name : {"conn_ms", "session", "first_seq", "last_seq", "gap_max_ms", "gap_avg_ms"})
    TEST_ASSERT_TRUE_MESSAGE(report["rx"][name].isNull(), name);
  for (const char* name : {"rssi_dbm", "rssi_min_dbm", "channel", "bssid", "last_disconnect_reason", "gw_rtt_ms", "gw_lost"})
    TEST_ASSERT_TRUE_MESSAGE(report["net"][name].isNull(), name);
  for (const char* name : {"temp_c", "rtt_ms", "cpu0_pct", "cpu1_pct", "stack_free_min", "ota_pct"})
    TEST_ASSERT_TRUE_MESSAGE(report["sys"][name].isNull(), name);
}

void test_nothing_is_lost_until_settled() {
  addRecords(3);
  telemetry->event(0, "boot");
  std::string first = telemetry->batch("b", 0, "");
  CHECK_TEXT(first, telemetry->batch("b", 0, ""));  // válasz nélkül ugyanazok a sorszámok mennek újra
  TEST_ASSERT_FALSE(telemetry->empty());
}

void test_only_what_was_sent_is_dropped() {
  addRecords(3);
  telemetry->event(0, "boot");
  // batch() a teljes sort elviszi; ami utána jön, az a nyugta után is marad
  batch();
  addRecords(1);
  telemetry->event(5000, "ws_connected");
  telemetry->settle();
  batch();
  TEST_ASSERT_EQUAL(1, reports());
  TEST_ASSERT_EQUAL(4, json["reports"][0]["report_no"].as<int>());
  TEST_ASSERT_EQUAL(1, eventCount());
  TEST_ASSERT_EQUAL(2, json["events"][0]["no"].as<int>());
  telemetry->settle();
  TEST_ASSERT_TRUE(telemetry->empty());
  telemetry->settle();  // üresen sem árt
  TEST_ASSERT_TRUE(telemetry->empty());
}

void test_long_outage_is_sent_in_order_in_batches() {
  addRecords(30);
  int next = 1;
  for (size_t size : {12, 12, 6}) {
    batch();
    TEST_ASSERT_EQUAL(size, reports());
    for (JsonObject report : json["reports"].as<JsonArray>()) TEST_ASSERT_EQUAL(next++, report["report_no"].as<int>());
    telemetry->settle();
  }
  TEST_ASSERT_TRUE(telemetry->empty());
}

void test_full_store_drops_the_oldest_and_counts_it() {
  create(5, 3);
  addRecords(8);
  for (int i = 0; i < 5; i++) telemetry->event(i * 5000, "boot");
  batch();
  TEST_ASSERT_EQUAL(5, reports());
  TEST_ASSERT_EQUAL(4, json["reports"][0]["report_no"].as<int>());
  TEST_ASSERT_EQUAL(3, json["reports"][0]["sys"]["reports_dropped"].as<int>());
  TEST_ASSERT_EQUAL(2, json["reports"][0]["sys"]["events_dropped"].as<int>());
  TEST_ASSERT_EQUAL(3, eventCount());
  TEST_ASSERT_EQUAL(3, json["events"][0]["no"].as<int>());
}

void test_overflow_during_sending_keeps_the_unsent_data() {
  create(5, 3);
  addRecords(5);
  for (int i = 0; i < 3; i++) telemetry->event(i * 5000, "boot");
  batch();       // 1–5. mérés és 1–3. esemény úton van
  addRecords(2);  // az 1. és a 2. kiesik, jön a 6. és a 7.
  telemetry->event(90000, "boot");
  telemetry->settle();
  batch();
  TEST_ASSERT_EQUAL(2, reports());
  TEST_ASSERT_EQUAL(6, json["reports"][0]["report_no"].as<int>());
  TEST_ASSERT_EQUAL(1, eventCount());
  TEST_ASSERT_EQUAL(4, json["events"][0]["no"].as<int>());
}

void test_backlog_shows_the_waiting_reports() {
  addRecords(3);
  batch();
  for (int i = 0; i < 3; i++) TEST_ASSERT_EQUAL(i, json["reports"][i]["sys"]["backlog"].as<int>());
  TEST_ASSERT_EQUAL_UINT32(3, telemetry->backlog());
}

void test_batch_never_exceeds_the_server_limit() {
  Record r;
  memset(static_cast<void*>(&r), 0xfe, sizeof r);  // minden szám hosszú
  memset(r.session, 's', sizeof r.session - 1);
  memset(r.bssid, 'b', sizeof r.bssid - 1);
  r.session[sizeof r.session - 1] = r.bssid[sizeof r.bssid - 1] = '\0';
  r.tempC = 54.5f;
  r.playing = r.connected = true;
  for (int i = 0; i < 60; i++) telemetry->add(r);
  std::string longest = "\"text\":\"" + std::string(140, 'x') + "\"";
  for (int i = 0; i < 50; i++) telemetry->event(i * 5000, "abcdefghijklmnopqrs", "%s", longest.c_str());
  int seen = 0;
  while (!telemetry->empty()) {
    std::string text = telemetry->batch("9f3a1c02", 0, "{\"fw\":\"" + std::string(600, 'h') + "\"}");
    TEST_ASSERT_LESS_THAN(16384, text.size());
    TEST_ASSERT_FALSE(deserializeJson(json, text));
    TEST_ASSERT_TRUE(reports() <= Telemetry::kMaxReports && eventCount() <= Telemetry::kMaxEvents);
    TEST_ASSERT_TRUE(reports() > 0);  // a sok esemény sem szoríthatja ki a méréseket
    seen += (int)reports();
    telemetry->settle();
  }
  TEST_ASSERT_EQUAL(60, seen);
}

void test_shrink_makes_smaller_batches_but_never_stalls() {
  addRecords(60);
  batch();
  size_t before = reports();
  telemetry->shrink();
  TEST_ASSERT_LESS_THAN(before + 1, batch()["reports"].size());
  for (int i = 0; i < 20; i++) telemetry->shrink();
  batch();
  TEST_ASSERT_TRUE(reports() >= 1 && reports() < before);
}

void test_failures_are_counted() {
  telemetry->failed();
  telemetry->failed();
  addRecords(1);
  TEST_ASSERT_EQUAL(2, batch()["reports"][0]["sys"]["report_failures"].as<int>());
}

// ---------- események ----------

void test_event_carries_its_own_time_and_data() {
  telemetry->event(1234, "underrun", "\"dur_ms\":%d,\"ended\":\"%s\"", 412, "resumed");
  JsonObject event = batch(99999)["events"][0];
  TEST_ASSERT_EQUAL_STRING("underrun", event["type"]);
  TEST_ASSERT_EQUAL(1234, event["uptime_ms"].as<int>());
  TEST_ASSERT_EQUAL(412, event["data"]["dur_ms"].as<int>());
  TEST_ASSERT_EQUAL_STRING("resumed", event["data"]["ended"]);
  TEST_ASSERT_TRUE(event["data"]["count"].isNull());
}

void test_same_events_within_a_second_are_merged() {
  for (int i = 0; i < 5; i++) telemetry->event(i * 100, "overflow", "\"text\":\"x\"");
  telemetry->event(500, "error");
  telemetry->event(600, "overflow");  // más típus közbejött, attól még ugyanaz
  telemetry->event(1000, "overflow");  // letelt az 1 mp
  batch();
  TEST_ASSERT_EQUAL(3, eventCount());
  TEST_ASSERT_EQUAL(6, json["events"][0]["data"]["count"].as<int>());
  TEST_ASSERT_EQUAL_STRING("x", json["events"][0]["data"]["text"]);
  TEST_ASSERT_EQUAL_STRING("error", json["events"][1]["type"]);
  TEST_ASSERT_TRUE(json["events"][2]["data"]["count"].isNull());
}

void test_merged_event_without_data_is_valid_json() {
  telemetry->event(0, "ws_failed");
  telemetry->event(1, "ws_failed");
  TEST_ASSERT_EQUAL(2, batch()["events"][0]["data"]["count"].as<int>());
}

void test_sent_event_is_not_merged_into() {
  telemetry->event(0, "overflow");
  batch();
  telemetry->event(10, "overflow");  // az első már úton van: ha beleolvadna, a nyugtával elveszne
  telemetry->settle();
  TEST_ASSERT_EQUAL(1, batch()["events"].size());
  TEST_ASSERT_EQUAL(2, json["events"][0]["no"].as<int>());
}

void test_too_long_event_does_not_break_the_json() {
  telemetry->event(0, "a_very_long_event_type_name", "\"text\":\"%s\"", std::string(500, 'x').c_str());
  JsonObject event = batch()["events"][0];
  TEST_ASSERT_EQUAL(0, event["data"].size());
  TEST_ASSERT_EQUAL_STRING("a_very_long_event_t", event["type"]);
}

// ---------- szélső érték ----------

void test_extreme_keeps_the_largest_or_smallest_until_read() {
  Extreme high, low;
  TEST_ASSERT_EQUAL_UINT32(kNone, high.take());
  for (uint32_t v : {5, 9, 7}) high.up(v), low.down(v);
  TEST_ASSERT_EQUAL_UINT32(9, high.take());
  TEST_ASSERT_EQUAL_UINT32(5, low.take());
  TEST_ASSERT_EQUAL_UINT32(kNone, high.take());
  high.up(0);
  TEST_ASSERT_EQUAL_UINT32(0, high.take());
}

// ---------- fogadás ----------

void test_gap_limits_are_exclusive() {
  StreamMeter meter(*telemetry);
  uint64_t now = 1000;
  uint32_t seq = 0;
  for (int gap : {0, 100, 101, 500, 501}) meter.packet(now += gap, seq++, 433, 300, -60);
  Record r;
  meter.take(now, r);
  TEST_ASSERT_EQUAL_UINT32(3, r.gaps100);
  TEST_ASSERT_EQUAL_UINT32(1, r.gaps500);
}

void test_stream_counts_packets_and_gaps() {
  StreamMeter meter(*telemetry);
  meter.connected(1000);
  meter.session("a1b2c3d4");
  uint64_t now = 1000;
  uint32_t seq = 10;
  for (int gap : {0, 26, 150, 600}) meter.packet(now += gap, seq++, 433, 300, -60);
  meter.malformed();
  Record r;
  meter.take(now, r);
  TEST_ASSERT_TRUE(r.connected);
  TEST_ASSERT_EQUAL_UINT32(776, r.connMs);
  TEST_ASSERT_EQUAL_STRING("a1b2c3d4", r.session);
  TEST_ASSERT_EQUAL_UINT32(10, r.firstSeq);
  TEST_ASSERT_EQUAL_UINT32(13, r.lastSeq);
  TEST_ASSERT_EQUAL_UINT32(4, r.packets);
  TEST_ASSERT_EQUAL_UINT32(4 * 433, (uint32_t)r.bytes);
  TEST_ASSERT_EQUAL_UINT32(600, r.gapMax);
  TEST_ASSERT_EQUAL_UINT32((26 + 150 + 600) / 3, r.gapAvg);
  TEST_ASSERT_EQUAL_UINT32(2, r.gaps100);
  TEST_ASSERT_EQUAL_UINT32(1, r.gaps500);
  TEST_ASSERT_EQUAL_UINT32(1, r.connects);
  TEST_ASSERT_EQUAL_UINT32(1, r.malformed);
  TEST_ASSERT_EQUAL_UINT32(0, r.missed);
  Record next;
  meter.take(now, next);  // az ablak újrakezdődik, az összesítő marad
  TEST_ASSERT_EQUAL_UINT32(kNone, next.gapMax);
  TEST_ASSERT_EQUAL_UINT32(kNone, next.gapAvg);
  TEST_ASSERT_EQUAL_UINT32(2, next.gaps100);
}

void test_long_silence_is_an_event_and_shows_while_it_lasts() {
  StreamMeter meter(*telemetry);
  meter.connected(0);
  meter.packet(1000, 1, 433, 300, -60);
  Record r;
  meter.take(4000, r);
  TEST_ASSERT_EQUAL_UINT32(3000, r.gapMax);
  meter.packet(5000, 2, 433, 7, -71);
  JsonObject event = batch()["events"][1];
  TEST_ASSERT_EQUAL_STRING("rx_stall", event["type"]);
  TEST_ASSERT_EQUAL(4000, event["data"]["gap_ms"].as<int>());
  TEST_ASSERT_EQUAL(2, event["data"]["seq"].as<int>());
  TEST_ASSERT_EQUAL(7, event["data"]["fill_ms"].as<int>());
  TEST_ASSERT_EQUAL(-71, event["data"]["rssi_dbm"].as<int>());
}

void test_missing_packets_are_counted_even_at_wraparound() {
  StreamMeter meter(*telemetry);
  meter.connected(0);
  meter.packet(1, 0xfffffffeu, 1, 0, 0);
  meter.packet(2, 2, 1, 0, 0);  // hiányzik: ffffffff, 0, 1
  meter.packet(3, 1, 1, 0, 0);  // visszalépés: nem veszteség
  Record r;
  meter.take(3, r);
  TEST_ASSERT_EQUAL_UINT32(3, r.missed);
  JsonObject event = batch()["events"][1];
  TEST_ASSERT_EQUAL_STRING("seq_gap", event["type"]);
  TEST_ASSERT_EQUAL(3, event["data"]["missed"].as<int>());
  TEST_ASSERT_TRUE(event["data"]["expected"].as<uint32_t>() == 0xffffffffu);
  TEST_ASSERT_EQUAL(2, event["data"]["got"].as<int>());
}

void test_reconnect_starts_a_new_count() {
  StreamMeter meter(*telemetry);
  meter.connected(0);
  meter.packet(10, 5, 1, 0, 0);
  meter.disconnected(20, "");
  meter.connected(60000);
  meter.packet(60010, 900, 1, 0, 0);  // sem hézag, sem perces szünet
  Record r;
  meter.take(60010, r);
  TEST_ASSERT_EQUAL_UINT32(900, r.firstSeq);
  TEST_ASSERT_EQUAL_UINT32(0, r.missed);
  TEST_ASSERT_EQUAL_UINT32(kNone, r.gapMax);
  TEST_ASSERT_EQUAL_UINT32(2, r.connects);
}

void test_closed_and_failed_connections_differ() {
  StreamMeter meter(*telemetry);
  meter.connected(1000);
  meter.disconnected(4000, "");
  meter.disconnected(6000, "Handshake failed: HTTP 403");
  meter.disconnected(9000, "timeout");
  Record r;
  meter.take(9000, r);
  TEST_ASSERT_FALSE(r.connected);
  TEST_ASSERT_EQUAL_UINT32(0, r.connMs);
  TEST_ASSERT_EQUAL_UINT32(2, r.wsFailures);
  batch();
  TEST_ASSERT_EQUAL_STRING("ws_closed", json["events"][1]["type"]);
  TEST_ASSERT_EQUAL(3000, json["events"][1]["data"]["conn_ms"].as<int>());
  TEST_ASSERT_EQUAL_STRING("ws_failed", json["events"][2]["type"]);
  TEST_ASSERT_EQUAL(403, json["events"][2]["data"]["http_status"].as<int>());
  TEST_ASSERT_TRUE(json["events"][3]["data"]["http_status"].isNull());
}

void test_long_session_id_is_cut() {
  StreamMeter meter(*telemetry);
  meter.session("0123456789012345678901234567890");
  Record r;
  meter.take(0, r);
  TEST_ASSERT_EQUAL_STRING("0123456789012345678", r.session);
}

// ---------- lejátszás ----------

void test_underrun_is_measured_until_the_sound_returns() {
  PlayMeter meter(*telemetry);
  meter.started(0, -60);
  meter.seq(77);
  meter.starved(1000);
  meter.starved(1100);  // ugyanaz a kihagyás
  Record during;
  meter.take(during);
  TEST_ASSERT_FALSE(during.playing);
  TEST_ASSERT_EQUAL_UINT32(1, during.underruns);
  meter.started(1412, -71);
  Record r;
  meter.take(r);
  TEST_ASSERT_TRUE(r.playing);
  TEST_ASSERT_EQUAL_UINT32(1, r.underruns);
  TEST_ASSERT_EQUAL_UINT32(412, r.underrunMs);
  JsonObject data = batch()["events"][0]["data"];
  TEST_ASSERT_EQUAL(412, data["dur_ms"].as<int>());
  TEST_ASSERT_EQUAL(77, data["seq"].as<int>());
  TEST_ASSERT_EQUAL(-71, data["rssi_dbm"].as<int>());
  TEST_ASSERT_EQUAL_STRING("resumed", data["ended"]);
}

void test_stop_closes_an_open_underrun() {
  PlayMeter meter(*telemetry);
  meter.started(0, 0);
  meter.stopped(500, 0);
  TEST_ASSERT_EQUAL(0, batch()["events"].size());  // sima vége: nem kihagyás
  meter.started(600, 0);
  meter.starved(1000);
  meter.stopped(1300, 0);
  Record r;
  meter.take(r);
  TEST_ASSERT_FALSE(r.playing);
  TEST_ASSERT_EQUAL_UINT32(300, r.underrunMs);
  TEST_ASSERT_EQUAL_STRING("stopped", batch()["events"][0]["data"]["ended"]);
}

void test_play_window_values_restart() {
  PlayMeter meter(*telemetry);
  for (uint32_t ms : {200, 50, 300}) meter.level(ms);
  for (uint32_t us : {4000, 8400, 100}) meter.decoded(us);
  meter.decodeError();
  Record r, next;
  meter.take(r);
  TEST_ASSERT_EQUAL_UINT32(50, r.fillMin);
  TEST_ASSERT_EQUAL_UINT32(300, r.fillMax);
  TEST_ASSERT_EQUAL_UINT32(8400, r.decodeUsMax);
  meter.take(next);
  TEST_ASSERT_EQUAL_UINT32(kNone, next.fillMin);
  TEST_ASSERT_EQUAL_UINT32(kNone, next.decodeUsMax);
  TEST_ASSERT_EQUAL_UINT32(1, next.decodeErrors);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_batch_is_a_valid_envelope);
  RUN_TEST(test_hello_is_sent_when_given);
  RUN_TEST(test_full_report_has_every_field);
  RUN_TEST(test_unmeasurable_fields_are_left_out);
  RUN_TEST(test_nothing_is_lost_until_settled);
  RUN_TEST(test_only_what_was_sent_is_dropped);
  RUN_TEST(test_long_outage_is_sent_in_order_in_batches);
  RUN_TEST(test_full_store_drops_the_oldest_and_counts_it);
  RUN_TEST(test_overflow_during_sending_keeps_the_unsent_data);
  RUN_TEST(test_backlog_shows_the_waiting_reports);
  RUN_TEST(test_batch_never_exceeds_the_server_limit);
  RUN_TEST(test_shrink_makes_smaller_batches_but_never_stalls);
  RUN_TEST(test_failures_are_counted);
  RUN_TEST(test_event_carries_its_own_time_and_data);
  RUN_TEST(test_same_events_within_a_second_are_merged);
  RUN_TEST(test_merged_event_without_data_is_valid_json);
  RUN_TEST(test_sent_event_is_not_merged_into);
  RUN_TEST(test_too_long_event_does_not_break_the_json);
  RUN_TEST(test_extreme_keeps_the_largest_or_smallest_until_read);
  RUN_TEST(test_stream_counts_packets_and_gaps);
  RUN_TEST(test_gap_limits_are_exclusive);
  RUN_TEST(test_long_silence_is_an_event_and_shows_while_it_lasts);
  RUN_TEST(test_missing_packets_are_counted_even_at_wraparound);
  RUN_TEST(test_reconnect_starts_a_new_count);
  RUN_TEST(test_closed_and_failed_connections_differ);
  RUN_TEST(test_long_session_id_is_cut);
  RUN_TEST(test_underrun_is_measured_until_the_sound_returns);
  RUN_TEST(test_stop_closes_an_open_underrun);
  RUN_TEST(test_play_window_values_restart);
  return UNITY_END();
}
