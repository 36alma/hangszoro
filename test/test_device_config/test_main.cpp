// src/DeviceConfig.cpp: két másolat, próbaidő, config.json átvétele, áramszünet.
#include <fstream>
#include <iterator>
#include <memory>

#include "Testing.h"

#include "../../src/DeviceConfig.cpp"
#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"
#include "MemoryStorage.h"

static MemoryStorage nvs, files;
static std::unique_ptr<DeviceConfig> config;

static DeviceConfig& boot(bool readOnly = false) {
  config.reset(new DeviceConfig(nvs, files));
  config->begin(readOnly);
  return *config;
}

// Egy már beállított hangszóró: a régi Wi-Fivel és tokennel.
static DeviceConfig& configured() {
  boot().change([](Settings& s) {
    s.ssid = "Regi";
    s.pass = "regijelszo";
    s.host = "10.0.0.5";
    s.token = "regi-token";
    s.key = "kulcs";
  });
  return *config;
}

void setUp() {
  nvs = MemoryStorage();
  files = MemoryStorage();
  MemoryStorage::stepsLeft = -1;
}
void tearDown() { config.reset(); }

// ---------- indulás, két másolat ----------

void test_empty_device_starts_with_the_defaults() {
  DeviceConfig& c = boot();
  CHECK_TEXT("alap", c.source());
  CHECK_TEXT("hangszoro", c.active().hostname);
  TEST_ASSERT_FALSE(c.active().usable());
  TEST_ASSERT_FALSE(c.onTrial());
  TEST_ASSERT_EQUAL(0, nvs.writes + files.writes);  // nincs mit menteni
}

void test_change_is_kept_in_both_copies() {
  configured();
  TEST_ASSERT_TRUE(nvs.items.count("beallitas"));
  CHECK_TEXT(nvs.items["beallitas"], files.items["beallitas"]);
  DeviceConfig& c = boot();
  CHECK_TEXT("nvs", c.source());
  CHECK_TEXT("Regi", c.active().ssid);
  CHECK_TEXT("kulcs", c.active().key);
}

void test_every_field_survives_a_restart() {
  boot().change([](Settings& s) {
    s.hostname = "h", s.ssid = "Iskola \"2\"", s.pass = "p", s.ssid2 = "s2", s.pass2 = "p2", s.ip = "1.2.3.4", s.mask = "m";
    s.gateway = "g", s.dns = "d", s.host = "sz", s.token = "t", s.name = "Díszterem", s.path = "/x", s.key = "k";
    s.port = 1, s.bck = 2, s.lrck = 3, s.din = 4, s.lsb = 0, s.sda = 5, s.scl = 6, s.rev = 4000000000u;
  });
  const Settings s = boot().active();
  CHECK_TEXT("h", s.hostname);
  CHECK_TEXT("Iskola \"2\"", s.ssid);
  CHECK_TEXT("p", s.pass);
  CHECK_TEXT("s2", s.ssid2);
  CHECK_TEXT("p2", s.pass2);
  CHECK_TEXT("1.2.3.4", s.ip);
  CHECK_TEXT("m", s.mask);
  CHECK_TEXT("g", s.gateway);
  CHECK_TEXT("d", s.dns);
  CHECK_TEXT("sz", s.host);
  CHECK_TEXT("t", s.token);
  CHECK_TEXT("Díszterem", s.name);
  CHECK_TEXT("/x", s.path);
  CHECK_TEXT("k", s.key);
  const int numbers[] = {s.port, s.bck, s.lrck, s.din, s.lsb, s.sda, s.scl}, expected[] = {1, 2, 3, 4, 0, 5, 6};
  TEST_ASSERT_EQUAL_INT_ARRAY(expected, numbers, 7);
  TEST_ASSERT_EQUAL_UINT32(4000000000u, s.rev);
}

void test_lost_copy_is_restored_from_the_other() {
  configured();
  const std::string record = nvs.items["beallitas"];
  nvs.items.erase("beallitas");
  CHECK_TEXT("fajl", boot().source());
  CHECK_TEXT("Regi", config->active().ssid);
  CHECK_TEXT(record, nvs.items["beallitas"]);
  files.items.erase("beallitas");
  CHECK_TEXT("nvs", boot().source());
  CHECK_TEXT(record, files.items["beallitas"]);
}

void test_any_damaged_byte_is_noticed() {
  configured();
  const std::string record = nvs.items["beallitas"];
  for (size_t i = 0; i < record.size(); i++) {
    nvs.items["beallitas"] = record;
    nvs.items["beallitas"][i] ^= 1;
    CHECK_TEXT("fajl", boot().source());
    CHECK_TEXT("Regi", config->active().ssid);
  }
  nvs.items["beallitas"] = record.substr(0, 40);  // félbemaradt
  CHECK_TEXT("fajl", boot().source());
  nvs.items["beallitas"] = files.items["beallitas"] = "szemét";
  CHECK_TEXT("alap", boot().source());
}

void test_newer_copy_wins() {
  configured();
  files.broken = true;
  config->change([](Settings& s) { s.ssid = "Uj"; });  // a fájl lemaradt
  files.broken = false;
  CHECK_TEXT("Uj", boot().active().ssid);
  CHECK_TEXT(nvs.items["beallitas"], files.items["beallitas"]);

  nvs.broken = true;
  config->change([](Settings& s) { s.ssid = "Legujabb"; });  // most az NVS
  nvs.broken = false;
  CHECK_TEXT("Legujabb", boot().active().ssid);
  CHECK_TEXT("fajl", config->source());
  CHECK_TEXT(files.items["beallitas"], nvs.items["beallitas"]);
}

void test_failed_save_changes_nothing() {
  configured();
  nvs.broken = files.broken = true;
  TEST_ASSERT_FALSE(config->change([](Settings& s) { s.ssid = "Uj"; }));
  CHECK_TEXT("Regi", config->active().ssid);
}

void test_steady_boot_does_not_wear_the_flash() {
  configured();
  boot();
  int before = nvs.writes + files.writes;
  boot().confirm();
  TEST_ASSERT_EQUAL(before, nvs.writes + files.writes);
}

// ---------- a kábelen feltöltött config.json ----------

void test_example_config_is_fully_imported() {
  std::ifstream file("data/config.example.json", std::ios::binary);
  TEST_ASSERT_TRUE_MESSAGE(file.good(), "a teszt a projekt mappájából fusson");
  files.items["config.json"] = std::string(std::istreambuf_iterator<char>(file), {});
  const Settings s = boot().active();
  CHECK_TEXT("config.json", config->source());
  CHECK_TEXT("Hangszoro", s.name);
  CHECK_TEXT("hangszoro", s.hostname);
  CHECK_TEXT("IDE_IRDANEVET", s.ssid);
  CHECK_TEXT("IDEirdjelszod", s.pass);
  CHECK_TEXT("10.0.0.1", s.ip);
  CHECK_TEXT("255.255.0.0", s.mask);
  CHECK_TEXT("10.0.255.254", s.gateway);
  CHECK_TEXT("10.0.255.254", s.dns);
  CHECK_TEXT("10.0.0.5", s.host);
  TEST_ASSERT_EQUAL(8766, s.port);
  CHECK_TEXT("/api/mixer/stream", s.path);
  CHECK_TEXT("IDEJONNATOKEN", s.token);
  const int numbers[] = {s.bck, s.lrck, s.din, s.lsb, s.sda, s.scl}, expected[] = {15, 17, 16, 1, 8, 18};
  TEST_ASSERT_EQUAL_INT_ARRAY(expected, numbers, 6);
}

void test_every_config_json_field_is_read() {
  files.items["config.json"] =
      "{\"device\":{\"name\":\"N\",\"hostname\":\"h\"},\"wifi\":{\"ssid\":\"S\",\"password\":\"P\"},"
      "\"net\":{\"ip\":\"1.1.1.1\",\"mask\":\"2.2.2.2\",\"gateway\":\"3.3.3.3\",\"dns\":\"4.4.4.4\"},"
      "\"endpoint\":{\"host\":\"sz\",\"port\":81,\"path\":\"/p\",\"token\":\"T\"},"
      "\"i2s\":{\"bck\":1,\"lrck\":2,\"din\":3,\"lsbJustified\":false},\"oled\":{\"sda\":4,\"scl\":5}}";
  const Settings s = boot().active();
  for (auto& [expected, actual] : std::initializer_list<std::pair<const char*, std::string>>{
           {"N", s.name}, {"h", s.hostname}, {"S", s.ssid}, {"P", s.pass}, {"1.1.1.1", s.ip}, {"2.2.2.2", s.mask},
           {"3.3.3.3", s.gateway}, {"4.4.4.4", s.dns}, {"sz", s.host}, {"/p", s.path}, {"T", s.token}})
    CHECK_TEXT(expected, actual);
  const int numbers[] = {s.port, s.bck, s.lrck, s.din, s.lsb, s.sda, s.scl}, expected[] = {81, 1, 2, 3, 0, 4, 5};
  TEST_ASSERT_EQUAL_INT_ARRAY(expected, numbers, 7);
}

void test_config_json_is_taken_once_until_it_changes() {
  files.items["config.json"] = "{\"wifi\":{\"ssid\":\"Fajlbol\"}}";
  CHECK_TEXT("Fajlbol", boot().active().ssid);
  config->change([](Settings& s) { s.ssid = "Kabelrol"; });
  CHECK_TEXT("Kabelrol", boot().active().ssid);  // ugyanaz a fájl nem írja vissza
  files.items["config.json"] = "{\"wifi\":{\"ssid\":\"Masik\"}}";
  CHECK_TEXT("Masik", boot().active().ssid);
}

void test_empty_or_wrong_config_json_fields_keep_the_old_value() {
  configured();
  config->change([](Settings& s) { s.ip = "10.0.0.9"; });
  files.items["config.json"] =
      "{\"wifi\":{\"ssid\":\"\",\"password\":5},\"endpoint\":{\"port\":\"80\",\"token\":null},"
      "\"i2s\":{\"bck\":\"15\",\"lsbJustified\":0},\"net\":{\"ip\":\"\"}}";
  const Settings s = boot().active();
  CHECK_TEXT("Regi", s.ssid);
  CHECK_TEXT("regijelszo", s.pass);
  CHECK_TEXT("regi-token", s.token);
  TEST_ASSERT_EQUAL(8766, s.port);
  TEST_ASSERT_EQUAL(15, s.bck);
  TEST_ASSERT_EQUAL(1, s.lsb);
  CHECK_TEXT("", s.ip);  // egyedül az üres IP jelent valamit: DHCP
}

void test_broken_config_json_is_ignored_as_a_whole() {
  configured();
  for (const char* bad : {"{\"wifi\":{\"ssid\":\"Fel", "[1,2]", "\"szöveg\"", ""}) {
    files.items["config.json"] = bad;
    CHECK_TEXT("Regi", boot().active().ssid);
    CHECK_TEXT("nvs", config->source());
  }
}

// ---------- új beállítás hálózatról, próbaidő ----------

void test_accepted_settings_run_on_trial_after_a_restart() {
  TEST_ASSERT_TRUE(configured().accept(7, "{\"ssid\":\"Uj\",\"token\":\"uj-token\"}"));
  CHECK_TEXT("Regi", config->active().ssid);  // újraindulásig a régi él
  DeviceConfig& c = boot();
  TEST_ASSERT_TRUE(c.onTrial());
  CHECK_TEXT("Uj", c.active().ssid);
  CHECK_TEXT("uj-token", c.active().token);
  CHECK_TEXT("regijelszo", c.active().pass);  // ami nincs benne, az marad
  TEST_ASSERT_EQUAL_UINT32(7, c.active().rev);
  TEST_ASSERT_EQUAL_UINT32(7, c.maxRev());
}

void test_confirmed_trial_is_final() {
  configured().accept(7, "{\"ssid\":\"Uj\"}");
  boot().confirm();
  TEST_ASSERT_FALSE(config->onTrial());
  boot();
  TEST_ASSERT_FALSE(config->onTrial());
  CHECK_TEXT("Uj", config->active().ssid);
}

void test_reverted_trial_restores_the_old_settings() {
  configured().accept(7, "{\"ssid\":\"Rossz\"}");
  boot().revert();
  CHECK_TEXT("Regi", config->active().ssid);
  boot();
  TEST_ASSERT_FALSE(config->onTrial());
  CHECK_TEXT("Regi", config->active().ssid);
  TEST_ASSERT_EQUAL_UINT32(7, config->failedRev());  // ezt jelenti a szervernek
  TEST_ASSERT_FALSE(config->accept(7, "{\"ssid\":\"Rossz\"}"));  // a bukott sorszám nem jöhet újra
  config->confirm();
  TEST_ASSERT_EQUAL_UINT32(0, boot().failedRev());
  TEST_ASSERT_EQUAL_UINT32(7, config->maxRev());
}

void test_restarting_trial_ends_after_three_boots() {
  configured().accept(7, "{\"ssid\":\"Osszeomlo\"}");
  for (int i = 0; i < DeviceConfig::kTrialBoots; i++) TEST_ASSERT_TRUE(boot().onTrial());
  TEST_ASSERT_FALSE(boot().onTrial());
  CHECK_TEXT("Regi", config->active().ssid);
  TEST_ASSERT_EQUAL_UINT32(7, config->failedRev());
}

void test_every_trial_gets_its_own_three_boots() {
  configured().accept(7, "{\"ssid\":\"A\"}");
  boot();
  boot();
  config->revert();
  TEST_ASSERT_TRUE(boot().accept(8, "{\"ssid\":\"B\"}"));
  for (int i = 0; i < DeviceConfig::kTrialBoots; i++) TEST_ASSERT_TRUE(boot().onTrial());
}

void test_accept_refuses_what_it_should() {
  TEST_ASSERT_TRUE(configured().accept(7, "{}"));
  boot().confirm();
  TEST_ASSERT_FALSE(config->accept(7, "{\"ssid\":\"Uj\"}"));  // visszajátszott
  TEST_ASSERT_FALSE(config->accept(6, "{\"ssid\":\"Uj\"}"));  // régebbi
  TEST_ASSERT_FALSE(config->accept(8, "nem json"));
  TEST_ASSERT_FALSE(config->accept(8, "[1]"));
  TEST_ASSERT_FALSE(config->accept(8, "{\"ssid\":\"\"}"));    // Wi-Fi nélkül többé nem érnénk el
  TEST_ASSERT_TRUE(config->accept(8, "{\"ssid\":\"Uj\"}"));
  boot();
  TEST_ASSERT_FALSE(config->accept(9, "{\"ssid\":\"Meg ujabb\"}"));  // próba alatt nem jöhet másik
}

void test_accept_fails_when_it_cannot_be_stored() {
  configured();
  nvs.broken = true;
  TEST_ASSERT_FALSE(config->accept(7, "{\"ssid\":\"Uj\"}"));
}

void test_network_cannot_touch_cable_only_fields() {
  configured().accept(7, "{\"key\":\"idegen\",\"name\":\"idegen\",\"path\":\"/idegen\",\"bck\":1,\"lrck\":1,\"din\":1,"
                         "\"lsb\":0,\"sda\":1,\"scl\":1,\"hostname\":\"uj\",\"port\":99}");
  const Settings s = boot().active();
  CHECK_TEXT("kulcs", s.key);
  CHECK_TEXT("Hangszoro", s.name);
  CHECK_TEXT("/api/mixer/stream", s.path);
  const int numbers[] = {s.bck, s.lrck, s.din, s.lsb, s.sda, s.scl}, expected[] = {15, 17, 16, 1, 8, 18};
  TEST_ASSERT_EQUAL_INT_ARRAY(expected, numbers, 6);
  CHECK_TEXT("uj", s.hostname);
  TEST_ASSERT_EQUAL(99, s.port);
}

void test_reply_address_is_used_unless_the_content_says_otherwise() {
  configured().accept(7, "{}", "10.0.0.77", 9000);
  CHECK_TEXT("10.0.0.77", boot().active().host);
  TEST_ASSERT_EQUAL(9000, config->active().port);
  config->confirm();
  config->accept(8, "{\"host\":\"10.0.0.88\",\"port\":1}", "10.0.0.77", 9000);
  CHECK_TEXT("10.0.0.88", boot().active().host);
  TEST_ASSERT_EQUAL(1, config->active().port);
}

void test_empty_text_from_the_network_clears_the_field() {
  configured();
  config->change([](Settings& s) { s.ip = "10.0.0.9", s.ssid2 = "Tartalek"; });
  config->accept(7, "{\"ip\":\"\",\"ssid2\":\"\",\"pass\":\"\"}");
  const Settings s = boot().active();
  CHECK_TEXT("", s.ip);
  CHECK_TEXT("", s.ssid2);
  CHECK_TEXT("", s.pass);
}

void test_confirm_keeps_the_trial_when_the_save_fails() {
  configured().accept(7, "{\"ssid\":\"Uj\"}");
  boot();
  nvs.broken = files.broken = true;
  config->confirm();
  TEST_ASSERT_TRUE(config->onTrial());
  nvs.broken = files.broken = false;
  config->confirm();
  TEST_ASSERT_FALSE(config->onTrial());
  CHECK_TEXT("Uj", boot().active().ssid);
}

void test_cable_command_beats_a_running_trial() {
  configured().accept(7, "{\"ssid\":\"Proba\"}");
  boot().change([](Settings& s) { s.ssid = "Kabel"; });
  TEST_ASSERT_FALSE(config->onTrial());
  boot();
  TEST_ASSERT_FALSE(config->onTrial());
  CHECK_TEXT("Kabel", config->active().ssid);
}

void test_new_server_address_is_saved_only_after_success() {
  configured().tryServer("10.0.0.50", 9000);
  CHECK_TEXT("10.0.0.50", config->active().host);
  CHECK_TEXT("10.0.0.5", boot().active().host);  // újraindulásnál elveszik
  config->tryServer("10.0.0.50", 9000);
  config->confirm();
  CHECK_TEXT("10.0.0.50", boot().active().host);
  TEST_ASSERT_EQUAL(9000, config->active().port);
}

// ---------- még nem igazolt firmware ----------

void test_unproven_firmware_does_not_touch_the_settings() {
  configured().accept(7, "{\"ssid\":\"Proba\"}");
  nvs.items.erase("beallitas");  // még a hiányzó másolatot sem pótolja
  const auto nvsBefore = nvs.items, filesBefore = files.items;
  DeviceConfig& c = boot(true);
  CHECK_TEXT("Regi", c.active().ssid);
  TEST_ASSERT_FALSE(c.onTrial());
  TEST_ASSERT_FALSE(c.accept(8, "{\"ssid\":\"Uj\"}"));
  TEST_ASSERT_FALSE(c.change([](Settings& s) { s.ssid = "Uj"; }));
  c.confirm();
  TEST_ASSERT_TRUE(nvsBefore == nvs.items);
  TEST_ASSERT_TRUE(filesBefore == files.items);
  c.release();
  TEST_ASSERT_TRUE(c.change([](Settings& s) { s.ssid = "Uj"; }));
}

// ---------- áramszünet ----------

// Végigpróbálja, hogy a `step` minden egyes írása előtt elmegy az áram; utána `check` egy tiszta indulás után fut.
static void cutPowerEverywhere(void (*prepare)(), void (*step)(), void (*check)()) {
  for (int at = 0;; at++) {
    TEST_ASSERT_LESS_THAN(50, at);
    setUp();
    prepare();
    MemoryStorage::stepsLeft = at;
    bool cut = false;
    try {
      step();
    } catch (const PowerCut&) {
      cut = true;
    }
    MemoryStorage::stepsLeft = -1;
    boot();
    check();
    if (!cut) return;
  }
}

void test_power_cut_during_a_cable_command() {
  cutPowerEverywhere([] { configured(); },
                     [] { config->change([](Settings& s) { s.ssid = "Uj", s.pass = "ujjelszo"; }); },
                     [] {
                       const Settings& s = config->active();
                       TEST_ASSERT_TRUE((s.ssid == "Regi" && s.pass == "regijelszo") || (s.ssid == "Uj" && s.pass == "ujjelszo"));
                       CHECK_TEXT(nvs.items["beallitas"], files.items["beallitas"]);
                     });
}

void test_power_cut_while_accepting() {
  cutPowerEverywhere([] { configured(); }, [] { config->accept(7, "{\"ssid\":\"Uj\"}"); },
                     [] { CHECK_TEXT(config->onTrial() ? "Uj" : "Regi", config->active().ssid); });
}

void test_power_cut_while_confirming() {
  cutPowerEverywhere([] { configured().accept(7, "{\"ssid\":\"Uj\"}"); },
                     [] { boot().confirm(); },
                     [] {
                       // a szerver már nyugtázta: vagy végleges, vagy a következő nyugta teszi azzá
                       CHECK_TEXT("Uj", config->active().ssid);
                       config->confirm();
                       TEST_ASSERT_FALSE(boot().onTrial());
                       CHECK_TEXT("Uj", config->active().ssid);
                     });
}

void test_power_cut_while_reverting() {
  cutPowerEverywhere([] {
                       configured().accept(7, "{\"ssid\":\"Rossz\"}");
                       boot();
                     },
                     [] { config->revert(); },
                     [] {
                       if (config->onTrial()) config->revert();
                       CHECK_TEXT("Regi", boot().active().ssid);
                       TEST_ASSERT_EQUAL_UINT32(7, config->failedRev());
                       TEST_ASSERT_EQUAL_UINT32(7, config->maxRev());
                     });
}

void test_power_cut_while_importing() {
  cutPowerEverywhere([] {
                       configured();
                       files.items["config.json"] = "{\"wifi\":{\"ssid\":\"Fajlbol\"}}";
                     },
                     [] { boot(); }, [] { CHECK_TEXT("Fajlbol", config->active().ssid); });
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_device_starts_with_the_defaults);
  RUN_TEST(test_change_is_kept_in_both_copies);
  RUN_TEST(test_every_field_survives_a_restart);
  RUN_TEST(test_lost_copy_is_restored_from_the_other);
  RUN_TEST(test_any_damaged_byte_is_noticed);
  RUN_TEST(test_newer_copy_wins);
  RUN_TEST(test_failed_save_changes_nothing);
  RUN_TEST(test_steady_boot_does_not_wear_the_flash);
  RUN_TEST(test_example_config_is_fully_imported);
  RUN_TEST(test_every_config_json_field_is_read);
  RUN_TEST(test_config_json_is_taken_once_until_it_changes);
  RUN_TEST(test_empty_or_wrong_config_json_fields_keep_the_old_value);
  RUN_TEST(test_broken_config_json_is_ignored_as_a_whole);
  RUN_TEST(test_accepted_settings_run_on_trial_after_a_restart);
  RUN_TEST(test_confirmed_trial_is_final);
  RUN_TEST(test_reverted_trial_restores_the_old_settings);
  RUN_TEST(test_restarting_trial_ends_after_three_boots);
  RUN_TEST(test_every_trial_gets_its_own_three_boots);
  RUN_TEST(test_accept_refuses_what_it_should);
  RUN_TEST(test_accept_fails_when_it_cannot_be_stored);
  RUN_TEST(test_network_cannot_touch_cable_only_fields);
  RUN_TEST(test_reply_address_is_used_unless_the_content_says_otherwise);
  RUN_TEST(test_empty_text_from_the_network_clears_the_field);
  RUN_TEST(test_confirm_keeps_the_trial_when_the_save_fails);
  RUN_TEST(test_cable_command_beats_a_running_trial);
  RUN_TEST(test_new_server_address_is_saved_only_after_success);
  RUN_TEST(test_unproven_firmware_does_not_touch_the_settings);
  RUN_TEST(test_power_cut_during_a_cable_command);
  RUN_TEST(test_power_cut_while_accepting);
  RUN_TEST(test_power_cut_while_confirming);
  RUN_TEST(test_power_cut_while_reverting);
  RUN_TEST(test_power_cut_while_importing);
  return UNITY_END();
}
