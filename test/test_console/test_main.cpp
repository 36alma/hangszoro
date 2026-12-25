// src/Console.cpp: az USB-s parancsok.
#include <memory>

#include "Testing.h"

#include "../../src/Console.cpp"
#include "../../src/DeviceConfig.cpp"
#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"
#include "MemoryStorage.h"
#include "ServerSide.h"

static MemoryStorage nvs, files;
static std::unique_ptr<DeviceConfig> config;
static Identity me;
static bool restart;

static std::string run(const std::string& line) { return console::run(line, *config, me, "HALOZAT", restart); }
static const Settings& now() { return config->active(); }

// A parancs hibát jelez, nem ment, és nem indít újra.
static void refuses(const std::string& line) {
  const auto before = nvs.items;
  std::string answer = run(line);
  TEST_ASSERT_TRUE_MESSAGE(answer.rfind("HIBA", 0) == 0 || answer.rfind("Parancsok:", 0) == 0, (line + " -> " + answer).c_str());
  TEST_ASSERT_FALSE_MESSAGE(restart, line.c_str());
  TEST_ASSERT_TRUE_MESSAGE(before == nvs.items, line.c_str());
}
static void accepts(const std::string& line) {
  CHECK_TEXT("Rendben, elmentve. Újraindulok.", run(line));
  TEST_ASSERT_TRUE_MESSAGE(restart, line.c_str());
}

void setUp() {
  nvs = MemoryStorage();
  files = MemoryStorage();
  me = server::speaker();
  config.reset(new DeviceConfig(nvs, files));
  config->begin();
  restart = false;
}
void tearDown() {}

void test_wifi() {
  accepts("wifi Iskola jelszo12");
  CHECK_TEXT("Iskola", now().ssid);
  CHECK_TEXT("jelszo12", now().pass);
  accepts("wifi \"Iskola 2\" \"szóközös jelszó\"");
  CHECK_TEXT("Iskola 2", now().ssid);
  CHECK_TEXT("szóközös jelszó", now().pass);
  accepts("wifi Nyilt");  // jelszó nélküli hálózat
  CHECK_TEXT("Nyilt", now().ssid);
  CHECK_TEXT("", now().pass);
  accepts("wifi " + std::string(32, 'n') + " " + std::string(63, 'j'));
}

void test_wifi_limits() {
  refuses("wifi");
  refuses("wifi \"\" jelszo12");
  refuses("wifi " + std::string(33, 'n') + " jelszo12");
  refuses("wifi Iskola rovid12");
  refuses("wifi Iskola " + std::string(64, 'j'));
  refuses("wifi Iskola 2 jelszo12");  // idézőjel nélküli szóköz
}

void test_second_wifi() {
  accepts("wifi Elso jelszo12");
  accepts("wifi2 Tartalek jelszo34");
  CHECK_TEXT("Elso", now().ssid);
  CHECK_TEXT("Tartalek", now().ssid2);
  CHECK_TEXT("jelszo34", now().pass2);
  accepts("wifi2 torol");
  CHECK_TEXT("", now().ssid2);
  CHECK_TEXT("", now().pass2);
  CHECK_TEXT("Elso", now().ssid);
}

void test_key_is_derived_not_stored() {
  accepts(std::string("kulcs ") + server::kEnrollKey);
  CHECK_TEXT("1385aa7bd71ae99246f0227effde0d045a351353084a16d2b40e95eac25c580e", now().key);
  for (const auto& storage : {nvs.items, files.items})
    for (const auto& item : storage) CHECK_LACKS(server::kEnrollKey, item.second);
  refuses("kulcs");
  refuses("kulcs 123456789012345");  // 15 karakter
  accepts("kulcs 1234567890123456");
}

void test_ip() {
  accepts("ip 10.0.0.3 255.255.255.0 10.0.0.1 8.8.8.8");
  CHECK_TEXT("10.0.0.3", now().ip);
  CHECK_TEXT("255.255.255.0", now().mask);
  CHECK_TEXT("10.0.0.1", now().gateway);
  CHECK_TEXT("8.8.8.8", now().dns);
  accepts("ip dhcp");
  CHECK_TEXT("", now().ip + now().mask + now().gateway + now().dns);
}

void test_ip_refuses_bad_addresses() {
  for (const char* bad : {"1.2.3", "1.2.3.4.5", "256.1.1.1", "1..2.3", ".1.2.3", "1.2.3.", "a.b.c.d", "1.2.3.-4", "99999999999.1.1.1"}) {
    refuses(std::string("ip ") + bad + " 255.255.255.0 10.0.0.1 10.0.0.1");
    refuses(std::string("ip 10.0.0.2 255.255.255.0 10.0.0.1 ") + bad);
  }
  refuses("ip");
  refuses("ip 10.0.0.2");
}

void test_server() {
  accepts("szerver 10.0.0.9 9000");
  CHECK_TEXT("10.0.0.9", now().host);
  TEST_ASSERT_EQUAL(9000, now().port);
  accepts("szerver csengo.local");  // port nélkül a régi marad
  CHECK_TEXT("csengo.local", now().host);
  TEST_ASSERT_EQUAL(9000, now().port);
  for (const char* bad : {"0", "65536", "-1", "abc"}) refuses(std::string("szerver 10.0.0.9 ") + bad);
  accepts("szerver 10.0.0.9 65535");
}

void test_state_tells_everything_but_the_secrets() {
  accepts("wifi Iskola TITOKjelszo");
  accepts("wifi2 Tartalek TITOKjelszo2");
  accepts("ip 10.0.0.3 255.255.255.0 10.0.0.1 8.8.8.8");
  accepts("kulcs TITOKTITOKTITOKTITOK");
  config->change([](Settings& s) { s.token = "TITOKtoken"; });
  std::string answer = run("allapot");
  TEST_ASSERT_FALSE(restart);
  for (const char* part : {"3e8004d4-55af-5947-a36a-85a096b29e0c (aa:bb:cc:dd:ee:03)", "Kulcs: van, token: van",
                           "Wi-Fi: \"Iskola\", jelszó: van, tartalék: \"Tartalek\"",
                           "IP: 10.0.0.3 / 255.255.255.0, átjáró 10.0.0.1, DNS 8.8.8.8", "Szerver: 192.168.1.10:8766",
                           "Beállítás: 0. változat", "HALOZAT"})
    CHECK_HAS(part, answer);
  CHECK_LACKS("TITOK", answer);
  CHECK_LACKS(now().key, answer);
}

void test_state_of_an_empty_device() {
  std::string answer = run("allapot");
  for (const char* part : {"Kulcs: nincs, token: nincs", "jelszó: nincs, tartalék: nincs", "IP: DHCP", "forrás: alap"})
    CHECK_HAS(part, answer);
}

void test_state_shows_the_trial() {
  accepts("wifi Regi jelszo12");
  config->accept(7, "{\"ssid\":\"Uj\"}");
  config.reset(new DeviceConfig(nvs, files));
  config->begin();
  CHECK_HAS("Beállítás: 7. változat, forrás: nvs, PRÓBAIDŐ", run("allapot"));
}

void test_restart_command() {
  CHECK_TEXT("Újraindulok.", run("ujraindit"));
  TEST_ASSERT_TRUE(restart);
}

void test_unknown_command_prints_the_help() {
  for (const char* line : {"segits", "allapot most", "WIFI a b", "ujraindit most"}) refuses(line);
  std::string help = run("?");
  for (const char* command : {"kulcs", "wifi", "wifi2", "ip", "szerver", "allapot", "torol nvs", "ujraindit"}) CHECK_HAS(command, help);
}

void test_empty_line_is_silent() {
  for (const char* line : {"", "   ", "\t\r\n"}) CHECK_TEXT("", run(line));
  TEST_ASSERT_FALSE(restart);
}

void test_extra_whitespace_is_ignored() {
  accepts("  wifi \t Iskola   jelszo12 \r\n");
  CHECK_TEXT("Iskola", now().ssid);
}

void test_failed_save_is_reported() {
  nvs.broken = files.broken = true;
  refuses("wifi Iskola jelszo12");
  nvs.broken = files.broken = false;
  config.reset(new DeviceConfig(nvs, files));
  config->begin(true);  // egy frissítés próbaideje alatt
  refuses("wifi Iskola jelszo12");
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_wifi);
  RUN_TEST(test_wifi_limits);
  RUN_TEST(test_second_wifi);
  RUN_TEST(test_key_is_derived_not_stored);
  RUN_TEST(test_ip);
  RUN_TEST(test_ip_refuses_bad_addresses);
  RUN_TEST(test_server);
  RUN_TEST(test_state_tells_everything_but_the_secrets);
  RUN_TEST(test_state_of_an_empty_device);
  RUN_TEST(test_state_shows_the_trial);
  RUN_TEST(test_restart_command);
  RUN_TEST(test_unknown_command_prints_the_help);
  RUN_TEST(test_empty_line_is_silent);
  RUN_TEST(test_extra_whitespace_is_ignored);
  RUN_TEST(test_failed_save_is_reported);
  return UNITY_END();
}
