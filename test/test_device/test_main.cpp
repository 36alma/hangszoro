// src/Device.cpp (prod build): Wi-Fi, mérések küldése, segítségkérés, frissítés, USB-s parancsok, a két tárhely.
// Alatta a valódi Agent, Telemetry, DeviceConfig, Provision, Ota és Console fut.
#include "../../src/Device.cpp"
#include "DeviceWorld.h"

void setUp() {
  factoryNew();
  configure();
}
void tearDown() {}

static JsonDocument lastPost() {
  JsonDocument json;
  TEST_ASSERT_FALSE(fake::requests.empty());
  TEST_ASSERT_FALSE(deserializeJson(json, fake::requests.back().body));
  return json;
}

// ---------- tárhelyek ----------

static void storageWorks(Storage& storage) {
  std::string value = "érintetlen";
  TEST_ASSERT_FALSE(storage.read("nincs", value));
  const std::string bytes("a\0b\xff", 4);
  TEST_ASSERT_TRUE(storage.write("x", bytes));
  TEST_ASSERT_TRUE(storage.read("x", value));
  CHECK_TEXT(bytes, value);
  TEST_ASSERT_TRUE(storage.write("x", "uj"));
  storage.read("x", value);
  CHECK_TEXT("uj", value);
  storage.erase("x");
  storage.erase("x");
  TEST_ASSERT_FALSE(storage.read("x", value));
}

void test_both_storages_keep_bytes() {
  storageWorks(gNvs);
  storageWorks(gFiles);
}

void test_file_write_is_all_or_nothing() {
  gFiles.write("x", "regi ertek");
  fake::diskFree = 3;
  TEST_ASSERT_FALSE(gFiles.write("x", "uj ertek"));
  std::string value;
  TEST_ASSERT_TRUE(gFiles.read("x", value));
  CHECK_TEXT("regi ertek", value);
}

void test_missing_storage_is_not_fatal() {
  fake::nvsFails = true;
  powerOn();
  CHECK_TEXT("fajl", gConfig.source());
  CHECK_TEXT("Regi", device::settings().ssid);
}

// ---------- indulás ----------

void test_boot_identifies_the_device() {
  CHECK_TEXT("aa:bb:cc:dd:ee:03", gMe.mac);
  CHECK_TEXT("3e8004d4-55af-5947-a36a-85a096b29e0c", gMe.uuid);
  TEST_ASSERT_TRUE(gMe.keyed() && gCryptoOk);
  TEST_ASSERT_EQUAL_UINT32(115200, fake::serialBaud);  // az USB-s parancsok prodban is élnek
}

void test_network_task_cannot_disturb_the_sound() {
  const fake::Task* network = fake::task("device");
  TEST_ASSERT_NOT_NULL(network);
  TEST_ASSERT_EQUAL(0, network->core);
  TEST_ASSERT_EQUAL_UINT32(1, network->priority);
}

void test_prod_build_logs_nothing() {
  serverAnswers();
  wifiUp();
  runFor(5000);
  wifiDown();
  runFor(30000);
  CHECK_TEXT("", fake::serialOut);
}

void test_boot_event_tells_how_it_started() {
  fake::resetReason = ESP_RST_BROWNOUT;
  powerOn();
  serverAnswers();
  wifiUp();
  runFor(100);
  JsonDocument json = lastPost();
  TEST_ASSERT_EQUAL_STRING("boot", json["events"][0]["type"]);
  TEST_ASSERT_EQUAL_STRING("brownout", json["events"][0]["data"]["reset_reason"]);
  TEST_ASSERT_EQUAL_STRING(ota::version(), json["events"][0]["data"]["fw"]);
  TEST_ASSERT_EQUAL_STRING("nvs", json["events"][0]["data"]["config"]);
  TEST_ASSERT_EQUAL(8, strlen(json["boot_id"]));
}

void test_reset_reasons() {
  const struct { int reason; const char* name; } cases[] = {
      {ESP_RST_POWERON, "poweron"}, {ESP_RST_SW, "software"}, {ESP_RST_PANIC, "panic"}, {ESP_RST_INT_WDT, "int_wdt"},
      {ESP_RST_TASK_WDT, "task_wdt"}, {ESP_RST_WDT, "wdt"}, {ESP_RST_BROWNOUT, "brownout"},
      {ESP_RST_DEEPSLEEP, "deepsleep"}, {ESP_RST_EXT, "external"}, {99, "unknown"}};
  for (auto& c : cases) {
    fake::resetReason = c.reason;
    TEST_ASSERT_EQUAL_STRING(c.name, resetReason());
  }
}

void test_uploaded_config_json_is_taken_over() {
  factoryNew();
  fake::files["/config.json"] = "{\"wifi\":{\"ssid\":\"Fajlbol\"},\"i2s\":{\"bck\":4}}";
  powerOn();
  CHECK_TEXT("Fajlbol", device::settings().ssid);
  TEST_ASSERT_EQUAL(4, device::settings().bck);
  CHECK_TEXT("Fajlbol", fake::wifi.joins[0].first);
}

void test_store_size_depends_on_the_memory() {
  for (bool psram : {true, false}) {
    fake::psram = psram;
    powerOn();
    for (int i = 0; i < 2000; i++) gTelemetry->add(Record());
    TEST_ASSERT_EQUAL_UINT32(psram ? 1800 : 60, gTelemetry->backlog());  // 1 óra, illetve 2 perc
  }
}

// ---------- Wi-Fi ----------

void test_wifi_is_set_up_for_streaming() {
  TEST_ASSERT_EQUAL(1, fake::wifi.joins.size());
  CHECK_TEXT("Regi", fake::wifi.joins[0].first);
  CHECK_TEXT("TITOKjelszo", fake::wifi.joins[0].second);
  TEST_ASSERT_EQUAL(WIFI_STA, fake::wifi.mode);
  TEST_ASSERT_FALSE(fake::wifi.sleep);       // az energiatakarékos mód késleltetné a hangot
  TEST_ASSERT_FALSE(fake::wifi.persistent);  // a jelszó nem kerül harmadik helyre
  TEST_ASSERT_TRUE(fake::wifi.autoReconnect);
  CHECK_TEXT("hangszoro", fake::wifi.hostname);
  CHECK_TEXT("", fake::wifi.config);  // IP nélkül DHCP
  TEST_ASSERT_EQUAL(0, fake::wifi.txPower);  // csak a C3 build csökkenti
}

void test_static_ip() {
  gConfig.change([](Settings& s) { s.ip = "10.0.0.3", s.mask = "255.255.255.0", s.gateway = "10.0.0.1", s.dns = "8.8.8.8"; });
  powerOn();
  CHECK_TEXT("10.0.0.3 10.0.0.1 255.255.255.0 8.8.8.8", fake::wifi.config);
}

void test_bad_static_ip_falls_back_to_dhcp() {
  gConfig.change([](Settings& s) { s.ip = "10.0.0.3", s.mask = "rossz"; });
  fake::wifi.config.clear();
  powerOn();
  CHECK_TEXT("", fake::wifi.config);
  TEST_ASSERT_EQUAL(1, fake::wifi.joins.size());
}

void test_device_without_wifi_settings_waits_for_a_command() {
  factoryNew();
  powerOn();
  TEST_ASSERT_FALSE(runFor(60000));
  TEST_ASSERT_EQUAL(0, fake::wifi.joins.size());
}

void test_second_wifi_is_tried_after_20_seconds() {
  gConfig.change([](Settings& s) { s.ssid2 = "Tartalek", s.pass2 = "p2"; });
  powerOn();
  runFor(19900);
  TEST_ASSERT_EQUAL(1, fake::wifi.joins.size());
  runFor(400);
  TEST_ASSERT_EQUAL(2, fake::wifi.joins.size());
  CHECK_TEXT("Tartalek", fake::wifi.joins[1].first);
  CHECK_TEXT("p2", fake::wifi.joins[1].second);
  runFor(21000);
  CHECK_TEXT("Regi", fake::wifi.joins[2].first);  // felváltva
  TEST_ASSERT_TRUE(fake::wifi.autoReconnect);
}

void test_single_wifi_is_retried_from_scratch() {
  runFor(21000);
  TEST_ASSERT_EQUAL(2, fake::wifi.joins.size());
  CHECK_TEXT("Regi", fake::wifi.joins[1].first);
}

void test_link_changes_become_events() {
  serverAnswers();
  fake::advance(3000);
  wifiUp();
  runFor(1000);
  TEST_ASSERT_EQUAL(1, fake::pings);
  CHECK_TEXT("10.0.0.1", fake::pingTarget);
  wifiDown(200);
  wifiDown(201);  // sikertelen próbálkozás, nem újabb szakadás
  fake::advance(500);
  runFor(100);
  TEST_ASSERT_EQUAL(0, fake::pings);
  wifiUp();
  runFor(3000);
  std::string events = sentEvents();
  CHECK_HAS("\"type\":\"net_up\"", events);
  CHECK_HAS("\"took_ms\":3000", events);
  CHECK_HAS("\"reason\":200,\"reason_name\":\"BEACON_TIMEOUT\"", events);
  TEST_ASSERT_EQUAL(1, countOf(events, "net_down"));
  JsonDocument json = lastPost();
  JsonObject net = json["reports"][0]["net"];
  TEST_ASSERT_EQUAL(1, net["disconnects"].as<int>());
  TEST_ASSERT_EQUAL(201, net["last_disconnect_reason"].as<int>());
}

// ---------- mérések ----------

void test_telemetry_reaches_the_server() {
  serverAnswers();
  wifiUp();
  runFor(2100);
  TEST_ASSERT_TRUE(fake::requests.size() >= 2);
  const fake::HttpRequest& first = fake::requests[0];
  CHECK_TEXT("POST", first.method);
  CHECK_TEXT("10.0.0.5", first.host);
  TEST_ASSERT_EQUAL(8766, first.port);
  CHECK_TEXT("/api/device/telemetry", first.path);
  CHECK_TEXT("application/json", first.headers.at("Content-Type"));
  CHECK_TEXT("Bearer TITOKtoken", first.headers.at("Authorization"));
  CHECK_HAS("\"hello\":", first.body);
  CHECK_LACKS("\"hello\":", fake::requests[1].body);
  TEST_ASSERT_TRUE(gAgent->confirmed());
}

void test_report_every_two_seconds_with_the_measured_values() {
  serverAnswers();
  wifiUp();
  gStats.ringCap = 32768;
  gStats.ringUsed = 8000;
  gStats.dropped = 2;
  runFor(1000);
  fake::wifi.rssi = -80;
  runFor(400);
  fake::wifi.rssi = -58;
  fake::pingCallbacks.on_ping_success(nullptr, nullptr);
  fake::pingCallbacks.on_ping_timeout(nullptr, nullptr);
  runFor(700);
  JsonDocument json = lastPost();
  JsonObject report = json["reports"][0];
  TEST_ASSERT_EQUAL(2000, report["window_ms"].as<int>());
  TEST_ASSERT_EQUAL(500, report["fill_ms"].as<int>());       // 8000 bájt 128 kbit/s-on
  TEST_ASSERT_EQUAL(2048, report["capacity_ms"].as<int>());
  TEST_ASSERT_EQUAL(2, report["drops"].as<int>());
  TEST_ASSERT_EQUAL(-58, report["net"]["rssi_dbm"].as<int>());
  TEST_ASSERT_EQUAL(-80, report["net"]["rssi_min_dbm"].as<int>());
  TEST_ASSERT_EQUAL(4, report["net"]["gw_rtt_ms"].as<int>());
  TEST_ASSERT_EQUAL(1, report["net"]["gw_lost"].as<int>());
  TEST_ASSERT_EQUAL_STRING("aa:bb:cc:dd:ee:ff", report["net"]["bssid"]);
  TEST_ASSERT_EQUAL_STRING("ESP32-S3", report["sys"]["chip"]);
  TEST_ASSERT_EQUAL(1000, report["sys"]["stack_free_min"].as<int>());
  TEST_ASSERT_EQUAL(150000, report["sys"]["heap_free"].as<int>());
  runFor(20000);
  TEST_ASSERT_EQUAL(11, lastPost()["reports"][0]["report_no"].as<int>());
}

void test_fill_uses_the_real_bitrate() {
  gStats.ringUsed = 8000;
  TEST_ASSERT_EQUAL_UINT32(500, device::fillMs());
  gStats.bitrateKbps = 64;
  TEST_ASSERT_EQUAL_UINT32(1000, device::fillMs());
}

void test_outage_is_stored_and_sent_later() {
  runFor(10100);  // nincs Wi-Fi
  TEST_ASSERT_EQUAL(0, fake::requests.size());
  serverAnswers();
  wifiUp();
  runFor(100);
  JsonDocument json = lastPost();
  TEST_ASSERT_EQUAL(5, json["reports"].size());
  TEST_ASSERT_TRUE(json["reports"][0]["net"]["rssi_dbm"].isNull());
}

void test_low_memory_is_reported_once_per_dip() {
  serverAnswers();
  wifiUp();
  fake::heapInternal = 20 * 1024 - 1;
  runFor(6500);
  TEST_ASSERT_EQUAL(1, countOf(sentEvents(), "low_heap"));
  fake::heapInternal = 100000;
  runFor(3000);
  fake::heapInternal = 1000;
  runFor(3000);
  TEST_ASSERT_EQUAL(2, countOf(sentEvents(), "low_heap"));
}

void test_cpu_load() {
  cpuPercent(0, 1000);
  fake::idleUs[0] += 250;
  TEST_ASSERT_EQUAL_UINT32(75, cpuPercent(0, 1000));
  fake::idleUs[0] += 5000;  // mérési hiba: 100% fölött sem lesz negatív
  TEST_ASSERT_EQUAL_UINT32(0, cpuPercent(0, 1000));
  TEST_ASSERT_EQUAL_UINT32(kNone, cpuPercent(0, 0));
  fake::cores = 1;  // C3
  TEST_ASSERT_EQUAL_UINT32(kNone, cpuPercent(1, 1000));
}

void test_only_four_tasks_are_watched() {
  for (int i = 0; i < 10; i++) device::watch(&gRtt);
  int used = 0;
  for (auto& watched : gWatched) used += watched != nullptr;
  TEST_ASSERT_EQUAL(4, used);
}

void test_custom_event() {
  serverAnswers();
  wifiUp();
  device::event("error", "a dekóder nem indult el");
  runFor(100);
  CHECK_HAS("\"text\":\"a dekóder nem indult el\"", sentEvents());
}

// ---------- új beállítás ----------

void test_new_settings_from_the_server_go_through_a_trial() {
  serverAnswers(",\"config\":" + server::box(server::speaker(), 7, "{\"ssid\":\"Uj\",\"host\":\"10.0.0.9\"}"));
  wifiUp();
  TEST_ASSERT_TRUE(runFor(1000));  // újraindul
  powerOn();
  CHECK_TEXT("Uj", fake::wifi.joins[0].first);
  serverAnswers();
  wifiUp();
  TEST_ASSERT_FALSE(runFor(1000));
  CHECK_TEXT("10.0.0.9", fake::requests[0].host);
  powerOn();
  TEST_ASSERT_FALSE(gConfig.onTrial());
  CHECK_TEXT("Uj", device::settings().ssid);
}

void test_wrong_settings_are_undone_after_three_minutes() {
  serverAnswers(",\"config\":" + server::box(server::speaker(), 7, "{\"ssid\":\"Rossz\"}"));
  wifiUp();
  runFor(1000);
  powerOn();
  fake::server = nullptr;
  TEST_ASSERT_FALSE(runFor(170000));
  TEST_ASSERT_TRUE(runFor(20000));
  powerOn();
  CHECK_TEXT("Regi", fake::wifi.joins[0].first);
  serverAnswers();
  wifiUp();
  runFor(1000);
  CHECK_HAS("config_reverted", sentEvents());
}

// ---------- segítségkérés ----------

void test_unreachable_server_makes_it_ask_for_help() {
  wifiUp();
  runFor(59000);
  TEST_ASSERT_EQUAL(0, fake::udpSent.size());
  runFor(2000);
  TEST_ASSERT_EQUAL(2, fake::udpSent.size());  // üzenetszórás és az ismert cím
  CHECK_TEXT("10.0.0.255", fake::udpSent[0].to);
  CHECK_TEXT("10.0.0.5", fake::udpSent[1].to);
  TEST_ASSERT_EQUAL(8767, fake::udpSent[0].port);
  TEST_ASSERT_EQUAL(8767, fake::udpPort);
  CHECK_TEXT("no_server", server::field(fake::udpSent[0].data, "reason"));
  CHECK_LACKS("TITOK", fake::udpSent[0].data);
}

void test_help_by_host_name_is_broadcast_only() {
  gConfig.change([](Settings& s) { s.host = "csengo.local"; });
  wifiUp();
  runFor(61000);
  TEST_ASSERT_EQUAL(1, fake::udpSent.size());
}

void test_help_brings_new_settings() {
  gConfig.change([](Settings& s) { s.token = ""; });
  powerOn();
  wifiUp();
  runFor(100);
  TEST_ASSERT_FALSE(fake::udpSent.empty());
  std::string nonce = server::field(fake::udpSent[0].data, "nonce");
  fake::udpInbox = {"szemét", server::reply(server::speaker(), nonce, "ready", "10.0.0.5", 8766,
                                              server::box(server::speaker(), 9, "{\"token\":\"uj\"}", nonce))};
  TEST_ASSERT_TRUE(runFor(100));
  powerOn();
  TEST_ASSERT_TRUE(gConfig.onTrial());
  CHECK_TEXT("uj", device::settings().token);
}

void test_moved_server_is_followed_without_a_restart() {
  uint32_t seen = 0;
  String host;
  uint16_t port = 0;
  TEST_ASSERT_TRUE(device::serverChanged(seen, host, port));
  CHECK_TEXT("10.0.0.5", host.c_str());
  TEST_ASSERT_EQUAL(8766, port);
  TEST_ASSERT_FALSE(device::serverChanged(seen, host, port));
  wifiUp();
  runFor(61000);
  std::string nonce = server::field(fake::udpSent.back().data, "nonce");
  fake::udpInbox = {server::reply(server::speaker(), nonce, "here", "10.0.0.50", 9000)};
  TEST_ASSERT_FALSE(runFor(100));
  TEST_ASSERT_TRUE(device::serverChanged(seen, host, port));  // ebből tudja a WebSocket-taszk
  CHECK_TEXT("10.0.0.50", host.c_str());
  TEST_ASSERT_EQUAL(9000, port);
}

void test_rejection_is_visible_to_the_stream() {
  fake::server = [](const fake::HttpRequest&) { return fake::HttpResponse{403, "{\"reason\":\"paused\"}"}; };
  wifiUp();
  runFor(100);
  TEST_ASSERT_TRUE(device::rejected());
  runFor(50000);
  TEST_ASSERT_EQUAL(1, fake::requests.size());
  TEST_ASSERT_EQUAL(0, fake::udpSent.size());  // szünetben nem kér segítséget
}

void test_rssi_is_never_positive() {
  TEST_ASSERT_EQUAL(0, device::rssi());
  wifiUp();
  sample(0);
  TEST_ASSERT_EQUAL(-58, device::rssi());
}

// ---------- frissítés ----------

static std::string image(size_t size = 50000) { return std::string(size, 'F'); }

// A szerver ajánlatot tesz a `version` verzióra, és le is adja a fájlt.
static void serverOffers(const std::string& version) {
  std::string offer = server::offer(server::speaker(), version, 50000, provision::hex(platform::sha256(image())));
  fake::server = [offer](const fake::HttpRequest& request) {
    if (request.path == "/api/device/firmware") return fake::HttpResponse{200, image()};
    return fake::HttpResponse{200, "{\"ok\":true,\"update\":" + offer + "}"};
  };
}

void test_update_is_installed_and_proves_itself() {
  serverOffers(ota::version());  // a „letöltött” verzió az, ami a tesztben úgyis fut
  wifiUp();
  TEST_ASSERT_TRUE(runFor(1000));
  TEST_ASSERT_TRUE(fake::ota.partitions[1].content == image());
  TEST_ASSERT_EQUAL(1, fake::ota.boot);
  CHECK_HAS("ota_start", sentEvents());
  TEST_ASSERT_EQUAL(100, lastPost()["reports"][lastPost()["reports"].size() - 1]["sys"]["ota_pct"].as<int>());

  fake::ota.running = 1;
  fake::ota.pendingVerify = true;
  powerOn();
  TEST_ASSERT_TRUE(gOta == ota::State::kUnproven);
  serverAnswers();
  wifiUp();
  TEST_ASSERT_FALSE(runFor(3000));
  TEST_ASSERT_TRUE(fake::ota.markedValid);
  CHECK_HAS("ota_done", sentEvents());
  TEST_ASSERT_TRUE(gConfig.change([](Settings&) {}));  // a beállítás újra írható
}

void test_failed_new_version_is_reported_by_the_old_one() {
  serverOffers("9.9.9");
  wifiUp();
  TEST_ASSERT_TRUE(runFor(1000));
  powerOn();  // a 9.9.9 nem vált be: megint a mostani verzió fut
  TEST_ASSERT_TRUE(gOta == ota::State::kReverted);
  serverAnswers();
  wifiUp();
  runFor(1000);
  CHECK_HAS("{\"no\":2,\"type\":\"ota_reverted\"", sentEvents());
  CHECK_HAS("\"version\":\"9.9.9\"", sentEvents());
  powerOn();
  TEST_ASSERT_TRUE(gOta == ota::State::kIdle);
}

void test_unproven_version_gives_up_after_three_minutes() {
  fake::ota.running = 1;
  fake::ota.pendingVerify = true;
  powerOn();
  wifiUp();
  TEST_ASSERT_FALSE(runFor(170000));
  TEST_ASSERT_EQUAL(0, fake::udpSent.size());  // próba alatt nem kér segítséget
  TEST_ASSERT_TRUE(runFor(20000));
  TEST_ASSERT_TRUE(fake::ota.markedInvalid);
  TEST_ASSERT_EQUAL(0, fake::ota.boot);
}

void test_unproven_version_never_formats_the_storage() {
  fake::mounts = false;
  fake::ota.pendingVerify = true;
  powerOn();
  TEST_ASSERT_FALSE(fake::formatted);
  CHECK_TEXT("nvs", gConfig.source());
  fake::nvs.erase("ota_n");
  fake::ota.pendingVerify = false;
  powerOn();
  TEST_ASSERT_TRUE(fake::formatted);  // igazolt firmware helyreállíthatja
}

void test_sound_beats_the_update() {
  gStats.wsConnected = true;
  gStats.mixStatus = 4;  // csengő
  serverOffers("9.9.9");
  wifiUp();
  TEST_ASSERT_FALSE(runFor(100));
  TEST_ASSERT_EQUAL(0, fake::ota.boot);
  CHECK_HAS("ota_failed", sentEvents());
  CHECK_HAS("közben megszólalt a hang", sentEvents());
  gStats.wsConnected = false;  // megszakadt streamnél az utolsó állapot már nem számít
  TEST_ASSERT_TRUE(runFor(5000));
}

// ---------- USB-s parancsok ----------

static std::string type(const std::string& text) {
  fake::serialOut.clear();
  fake::serialIn = text;
  bool restarted = runFor(20);
  return fake::serialOut + (restarted ? "[újraindul]" : "");
}

void test_console_commands_work_over_usb() {
  CHECK_TEXT("Rendben, elmentve. Újraindulok.\n[újraindul]", type("wifi \"Iskola 2\" jelszo12\r\n"));
  powerOn();
  CHECK_TEXT("Iskola 2", fake::wifi.joins[0].first);
  CHECK_TEXT("Újraindulok.\n[újraindul]", type("ujraindit\n"));
}

void test_console_state() {
  serverAnswers();
  std::string answer = type("allapot\n");
  CHECK_HAS(std::string("Firmware: ") + ota::version() + ", Wi-Fi: nincs kapcsolat\nSzerver: még nem érte el", answer);
  wifiUp();
  runFor(300);
  answer = type("allapot\n");
  CHECK_HAS("Wi-Fi: kapcsolódva, 10.0.0.3, -58 dBm\nSzerver: eléri", answer);
  CHECK_LACKS("TITOK", answer);
  gCryptoOk = false;
  CHECK_HAS("HIBA: a titkosítás önellenőrzése nem sikerült", type("allapot\n"));
}

void test_console_editing() {
  CHECK_TEXT("Újraindulok.\n[újraindul]", type("\n\r\nujraindX\bit\n"));
  gLine.clear();
  CHECK_TEXT("", type("\b\b"));
  CHECK_TEXT("", type("ujra"));  // Enter nélkül még vár
  CHECK_TEXT("Újraindulok.\n[újraindul]", type("indit\r"));
  type(std::string(5000, 'x'));
  TEST_ASSERT_EQUAL_size_t(200, gLine.size());
}

void test_erased_copy_comes_back_from_the_other() {
  CHECK_TEXT("Törölve. Újraindulok.\n[újraindul]", type("torol nvs\n"));
  TEST_ASSERT_EQUAL(0, fake::nvs.count("beallitas"));
  powerOn();
  CHECK_TEXT("fajl", gConfig.source());
  CHECK_TEXT("Regi", device::settings().ssid);
  TEST_ASSERT_EQUAL(1, fake::nvs.count("beallitas"));
  type("torol fajl\n");
  TEST_ASSERT_EQUAL(0, fake::files.count("/beallitas"));
  powerOn();
  CHECK_TEXT("nvs", gConfig.source());
}

void test_no_secret_leaves_the_device_except_the_token_header() {
  serverAnswers();
  wifiUp();
  runFor(5000);
  for (const char* command : {"allapot\n", "?\n"}) CHECK_LACKS("TITOK", type(command));
  for (const fake::HttpRequest& request : fake::requests) {
    CHECK_LACKS("TITOK", request.body);
    CHECK_LACKS(gSettings.key, request.body);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_both_storages_keep_bytes);
  RUN_TEST(test_file_write_is_all_or_nothing);
  RUN_TEST(test_missing_storage_is_not_fatal);
  RUN_TEST(test_boot_identifies_the_device);
  RUN_TEST(test_network_task_cannot_disturb_the_sound);
  RUN_TEST(test_prod_build_logs_nothing);
  RUN_TEST(test_boot_event_tells_how_it_started);
  RUN_TEST(test_reset_reasons);
  RUN_TEST(test_uploaded_config_json_is_taken_over);
  RUN_TEST(test_store_size_depends_on_the_memory);
  RUN_TEST(test_wifi_is_set_up_for_streaming);
  RUN_TEST(test_static_ip);
  RUN_TEST(test_bad_static_ip_falls_back_to_dhcp);
  RUN_TEST(test_device_without_wifi_settings_waits_for_a_command);
  RUN_TEST(test_second_wifi_is_tried_after_20_seconds);
  RUN_TEST(test_single_wifi_is_retried_from_scratch);
  RUN_TEST(test_link_changes_become_events);
  RUN_TEST(test_telemetry_reaches_the_server);
  RUN_TEST(test_report_every_two_seconds_with_the_measured_values);
  RUN_TEST(test_fill_uses_the_real_bitrate);
  RUN_TEST(test_outage_is_stored_and_sent_later);
  RUN_TEST(test_low_memory_is_reported_once_per_dip);
  RUN_TEST(test_cpu_load);
  RUN_TEST(test_only_four_tasks_are_watched);
  RUN_TEST(test_custom_event);
  RUN_TEST(test_new_settings_from_the_server_go_through_a_trial);
  RUN_TEST(test_wrong_settings_are_undone_after_three_minutes);
  RUN_TEST(test_unreachable_server_makes_it_ask_for_help);
  RUN_TEST(test_help_by_host_name_is_broadcast_only);
  RUN_TEST(test_help_brings_new_settings);
  RUN_TEST(test_moved_server_is_followed_without_a_restart);
  RUN_TEST(test_rejection_is_visible_to_the_stream);
  RUN_TEST(test_rssi_is_never_positive);
  RUN_TEST(test_update_is_installed_and_proves_itself);
  RUN_TEST(test_failed_new_version_is_reported_by_the_old_one);
  RUN_TEST(test_unproven_version_gives_up_after_three_minutes);
  RUN_TEST(test_unproven_version_never_formats_the_storage);
  RUN_TEST(test_sound_beats_the_update);
  RUN_TEST(test_console_commands_work_over_usb);
  RUN_TEST(test_console_state);
  RUN_TEST(test_console_editing);
  RUN_TEST(test_erased_copy_comes_back_from_the_other);
  RUN_TEST(test_no_secret_leaves_the_device_except_the_token_header);
  return UNITY_END();
}
