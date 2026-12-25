// src/Agent.cpp: mikor küldünk, mit jelent a szerver válasza, mikor kérünk segítséget.
#include <memory>

#include "Testing.h"

#include "../../src/Agent.cpp"
#include "../../src/DeviceConfig.cpp"
#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"
#include "../../src/Telemetry.cpp"
#include "MemoryStorage.h"
#include "ServerSide.h"

static MemoryStorage nvs, files;
static std::unique_ptr<DeviceConfig> config;
static std::unique_ptr<Telemetry> telemetry;
static std::unique_ptr<Agent> agent;
static Record records[50];
static Event events[20];
static Identity me;

static Agent& boot() {
  config.reset(new DeviceConfig(nvs, files));
  config->begin();
  telemetry.reset(new Telemetry(records, 50, events, 20));
  agent.reset(new Agent(*config, *telemetry, me, "1.0.0", "9f3a1c02"));
  return *agent;
}

static JsonDocument sent(uint64_t now) {
  JsonDocument json;
  TEST_ASSERT_FALSE(deserializeJson(json, agent->body(now)));
  return json;
}
static bool post(uint64_t now, int status, const std::string& reply = "{}") {
  agent->body(now);
  return agent->answered(now, status, reply);
}
// Segítségkérés, és a benne lévő nonce.
static std::string help(uint64_t now) { return server::field(agent->help(now), "nonce"); }

void setUp() {
  me = server::speaker();
  nvs = MemoryStorage();
  files = MemoryStorage();
  boot();
  config->change([](Settings& s) { s.ssid = "Regi", s.token = "t", s.host = "10.0.0.5"; });
  boot();
}
void tearDown() {}

// ---------- telemetria ----------

void test_first_post_introduces_the_device() {
  TEST_ASSERT_TRUE(agent->postDue(0));
  JsonDocument json = sent(0);
  JsonObject hello = json["hello"];
  CHECK_TEXT(me.uuid, hello["uuid"].as<std::string>());
  CHECK_TEXT(me.mac, hello["mac"].as<std::string>());
  TEST_ASSERT_EQUAL_STRING("1.0.0", hello["fw"]);
  TEST_ASSERT_EQUAL_STRING("9f92947bb00e6a7e19642ab8d9dc3929a4e2ac5234722863b64b57df6034dab1", hello["proof"]);
  TEST_ASSERT_EQUAL(0, hello["cfg"]["rev"].as<int>());
  TEST_ASSERT_EQUAL_STRING("Regi", hello["cfg"]["ssid"]);
  TEST_ASSERT_EQUAL_STRING("10.0.0.5", hello["cfg"]["host"]);
  TEST_ASSERT_EQUAL(8766, hello["cfg"]["port"].as<int>());
  for (const char* name : {"hostname", "ssid2", "ip", "mask", "gateway", "dns"})
    TEST_ASSERT_TRUE_MESSAGE(hello["cfg"][name].is<const char*>(), name);
}

void test_hello_never_carries_a_secret() {
  config->change([](Settings& s) {
    s.token = "TITOK1", s.pass = "TITOK2", s.pass2 = "TITOK3", s.key = "TITOK4";
  });
  CHECK_LACKS("TITOK", agent->body(0));
}

void test_hello_without_a_key_has_no_proof() {
  me.key.clear();
  TEST_ASSERT_TRUE(sent(0)["hello"]["proof"].isNull());
}

void test_no_post_without_token_or_host() {
  config->change([](Settings& s) { s.token = ""; });
  TEST_ASSERT_FALSE(agent->postDue(0));
  config->change([](Settings& s) { s.token = "t", s.host = ""; });
  TEST_ASSERT_FALSE(agent->postDue(0));
}

void test_success_confirms_and_drops_what_was_sent() {
  telemetry->add(Record());
  TEST_ASSERT_FALSE(agent->confirmed());
  TEST_ASSERT_FALSE(post(1000, 200));
  TEST_ASSERT_TRUE(agent->confirmed());
  TEST_ASSERT_TRUE(telemetry->empty());
  TEST_ASSERT_FALSE(agent->postDue(5000));  // nincs új adat
  telemetry->add(Record());
  TEST_ASSERT_FALSE(agent->postDue(1999));
  TEST_ASSERT_TRUE(agent->postDue(2000));   // két küldés között 1 mp
  TEST_ASSERT_TRUE(sent(2000)["hello"].isNull());
}

void test_failed_hello_is_repeated() {
  post(0, 503);
  TEST_ASSERT_FALSE(agent->confirmed());
  TEST_ASSERT_FALSE(sent(2000)["hello"].isNull());
}

void test_retry_times_follow_the_status() {
  const struct { int status; uint32_t wait; } cases[] = {{0, 2000}, {500, 2000}, {503, 2000}, {413, 2000}, {429, 10000}, {401, 60000}, {403, 60000}};
  for (auto& c : cases) {
    boot();
    telemetry->add(Record());
    TEST_ASSERT_FALSE(post(1000, c.status, "nem json"));
    TEST_ASSERT_FALSE_MESSAGE(telemetry->empty(), "az adat csak 200 után dobható el");
    TEST_ASSERT_FALSE(agent->postDue(1000 + c.wait - 1));
    TEST_ASSERT_TRUE(agent->postDue(1000 + c.wait));
    TEST_ASSERT_EQUAL(c.status == 401 || c.status == 403, agent->rejected());
  }
}

void test_bad_batch_is_thrown_away() {
  telemetry->add(Record());
  post(0, 400);
  TEST_ASSERT_TRUE(telemetry->empty());
}

void test_failures_reach_the_reports() {
  post(0, 0);
  post(2000, 500);
  telemetry->add(Record());
  TEST_ASSERT_EQUAL(2, sent(4000)["reports"][0]["sys"]["report_failures"].as<int>());
}

void test_too_large_batch_shrinks() {
  for (int i = 0; i < 50; i++) telemetry->add(Record());
  size_t before = agent->body(0).size();
  agent->answered(0, 413, "");
  agent->answered(0, 413, "");
  TEST_ASSERT_LESS_THAN(before, agent->body(0).size());
}

// ---------- új beállítás a válaszban ----------

void test_sealed_settings_start_a_trial() {
  TEST_ASSERT_TRUE(post(0, 200, "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Uj\"}") + "}"));
  boot();
  TEST_ASSERT_TRUE(config->onTrial());
  CHECK_TEXT("Uj", config->active().ssid);
  TEST_ASSERT_EQUAL(7, sent(0)["hello"]["cfg"]["rev"].as<int>());
  post(100, 200);
  TEST_ASSERT_FALSE(config->onTrial());  // a szerver nyugtája tette véglegessé
}

void test_settings_not_meant_for_us_are_ignored() {
  Identity other = me;
  other.key = std::string(32, 'x');
  TEST_ASSERT_FALSE(post(0, 200, "{\"config\":" + server::box(other, 7, "{\"ssid\":\"Uj\"}") + "}"));
  // UDP-válaszból átemelt doboz: más nonce-ra szólt
  TEST_ASSERT_FALSE(post(0, 200, "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Uj\"}", "abc") + "}"));
  TEST_ASSERT_FALSE(post(0, 200, "{\"config\":{\"rev\":7,\"ssid\":\"Uj\"}}"));
  boot();
  TEST_ASSERT_FALSE(config->onTrial());
}

void test_settings_in_an_error_reply_do_not_count() {
  TEST_ASSERT_FALSE(post(0, 503, "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Uj\"}") + "}"));
  TEST_ASSERT_FALSE(boot().rejected() || config->onTrial());
}

void test_replayed_settings_are_refused() {
  const std::string reply = "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Uj\"}") + "}";
  post(0, 200, reply);
  boot();
  post(0, 200);
  TEST_ASSERT_FALSE(post(1000, 200, reply));
}

void test_trial_ends_after_three_minutes() {
  post(0, 200, "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Rossz\"}") + "}");
  boot();
  TEST_ASSERT_FALSE(agent->trialOver(179999));
  TEST_ASSERT_TRUE(agent->trialOver(180000));
  boot();
  CHECK_TEXT("Regi", config->active().ssid);
  JsonDocument json = sent(0);
  TEST_ASSERT_EQUAL_STRING("config_reverted", json["events"][0]["type"]);
  TEST_ASSERT_EQUAL(7, json["events"][0]["data"]["rev"].as<int>());
  TEST_ASSERT_FALSE(agent->trialOver(180000));
}

// ---------- frissítési ajánlat ----------

void test_signed_offer_is_handed_out_once() {
  TEST_ASSERT_FALSE(post(0, 200, "{\"update\":" + server::offer(me, "1.1.0", 1000, "ab") + "}"));
  Offer offer = agent->takeOffer();
  TEST_ASSERT_TRUE(offer.valid());
  CHECK_TEXT("1.1.0", offer.version);
  TEST_ASSERT_FALSE(agent->takeOffer().valid());
}

void test_forged_offer_is_ignored() {
  Identity other = me;
  other.key = std::string(32, 'x');
  post(0, 200, "{\"update\":" + server::offer(other, "1.1.0", 1000, "ab") + "}");
  TEST_ASSERT_FALSE(agent->takeOffer().valid());
}

void test_unproven_firmware_takes_nothing() {
  agent->hold(true);
  TEST_ASSERT_FALSE(post(0, 200, "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Uj\"}") + "}"));
  post(1000, 200, "{\"update\":" + server::offer(me, "1.1.0", 1000, "ab") + "}");
  TEST_ASSERT_FALSE(agent->takeOffer().valid());
  TEST_ASSERT_TRUE(agent->confirmed());  // a nyugta attól még számít: ebből tudjuk, hogy jó a firmware
  TEST_ASSERT_FALSE(agent->helpDue(10000000));
}

// ---------- segítségkérés ----------

void test_help_reasons() {
  TEST_ASSERT_FALSE(agent->helpDue(60000));
  TEST_ASSERT_TRUE(agent->helpDue(60001));
  CHECK_TEXT("no_server", server::field(agent->help(60001), "reason"));
  for (const char* why : {"bad_token", "expired", "ip_mismatch"}) {
    boot();
    post(1000, 403, std::string("{\"reason\":\"") + why + "\"}");
    CHECK_TEXT(why, agent->trouble());
    TEST_ASSERT_TRUE(agent->helpDue(1001));
    CHECK_TEXT(why, server::field(agent->help(1001), "reason"));
  }
  config->change([](Settings& s) { s.token = ""; });
  boot();
  CHECK_TEXT("no_config", server::field(agent->help(0), "reason"));
}

void test_paused_or_disabled_device_just_waits() {
  for (const char* why : {"paused", "disabled", "ismeretlen"}) {
    boot();
    post(1000, 401, std::string("{\"reason\":\"") + why + "\"}");
    TEST_ASSERT_TRUE(agent->rejected());
    TEST_ASSERT_FALSE(agent->helpDue(50000));
  }
}

void test_success_clears_the_trouble() {
  post(0, 401, "{\"reason\":\"expired\"}");
  post(60000, 200);
  CHECK_TEXT("", agent->trouble());
  TEST_ASSERT_FALSE(agent->rejected() || agent->helpDue(60001));
}

void test_no_help_without_a_key_or_during_a_trial() {
  me.key.clear();
  TEST_ASSERT_FALSE(agent->helpDue(100000));
  me = server::speaker();
  TEST_ASSERT_TRUE(agent->helpDue(100000));
  post(0, 200, "{\"config\":" + server::box(me, 7, "{\"ssid\":\"Uj\"}") + "}");
  boot();
  TEST_ASSERT_FALSE(agent->helpDue(100000));
}

void test_help_repeats_after_10_to_30_seconds() {
  uint64_t now = 100000;
  for (int i = 0; i < 50; i++) {
    agent->help(now);
    TEST_ASSERT_FALSE(agent->helpDue(now + 9999));
    TEST_ASSERT_TRUE(agent->helpDue(now + 30000));
    now += 30000;
  }
}

void test_help_request_is_signed_and_always_new() {
  std::string first = agent->help(100000), second = agent->help(130000);
  TEST_ASSERT_FALSE(server::field(first, "nonce") == server::field(second, "nonce"));
  TEST_ASSERT_EQUAL_size_t(32, server::field(first, "nonce").size());
  CHECK_TEXT(provision::sign(me.key, {"hello", me.uuid, me.mac, "1.0.0", "no_server", "0", server::field(first, "nonce")}),
             server::field(first, "sig"));
}

void test_ready_reply_brings_the_settings_back() {
  std::string nonce = help(100000), sealed = server::box(me, 9, "{\"token\":\"uj\"}", nonce);
  TEST_ASSERT_TRUE(agent->heard(100100, server::reply(me, nonce, "ready", "10.0.0.77", 9000, sealed)));
  boot();
  TEST_ASSERT_TRUE(config->onTrial());
  CHECK_TEXT("uj", config->active().token);
  CHECK_TEXT("10.0.0.77", config->active().host);  // ha a doboz nem mond mást, a válaszadó címe él
  TEST_ASSERT_EQUAL(9000, config->active().port);
}

void test_reply_counts_once_and_only_to_the_last_request() {
  std::string old = help(100000), nonce = help(130000);
  auto ready = [](const std::string& to) {
    return server::reply(me, to, "ready", "10.0.0.77", 9000, server::box(me, 9, "{\"token\":\"uj\"}", to));
  };
  TEST_ASSERT_FALSE(agent->heard(130100, ready(old)));
  TEST_ASSERT_FALSE(agent->heard(130200, server::reply(me, nonce, "waiting", "10.0.0.77", 9000)));
  TEST_ASSERT_FALSE(agent->heard(130300, ready(nonce)));  // erre a kérésre már jött válasz
  TEST_ASSERT_FALSE(agent->heard(130400, "szemét"));
}

void test_paused_reply_waits_five_minutes() {
  agent->heard(100100, server::reply(me, help(100000), "paused", "10.0.0.5", 8766));
  TEST_ASSERT_FALSE(agent->helpDue(100100 + 299999));
  TEST_ASSERT_TRUE(agent->helpDue(100100 + 300000));
}

void test_moved_server_is_tried_then_saved() {
  post(0, 200);
  TEST_ASSERT_FALSE(agent->heard(100100, server::reply(me, help(100000), "here", "10.0.0.50", 9000)));
  CHECK_TEXT("10.0.0.50", config->active().host);
  TEST_ASSERT_TRUE(agent->postDue(100100));
  TEST_ASSERT_FALSE(sent(100100)["hello"].isNull());  // az új helyen újra bemutatkozik
  agent->answered(100200, 200, "{}");
  TEST_ASSERT_FALSE(agent->trialOver(100200 + 100000));
  CHECK_TEXT("10.0.0.50", config->active().host);
  boot();
  CHECK_TEXT("10.0.0.50", config->active().host);
}

void test_wrong_new_address_is_given_up_after_a_minute() {
  agent->heard(100000, server::reply(me, help(100000), "here", "10.0.0.50", 9000));
  agent->heard(130000, server::reply(me, help(130000), "here", "10.0.0.51", 9000));  // közben még egy cím jött
  TEST_ASSERT_FALSE(agent->trialOver(190000));
  CHECK_TEXT("10.0.0.51", config->active().host);
  TEST_ASSERT_FALSE(agent->trialOver(190001));
  CHECK_TEXT("10.0.0.5", config->active().host);  // az eredeti, nem az első próba
  TEST_ASSERT_EQUAL(8766, config->active().port);
}

void test_same_address_changes_nothing() {
  post(0, 200);
  agent->heard(100000, server::reply(me, help(100000), "here", "10.0.0.5", 8766));
  TEST_ASSERT_FALSE(agent->postDue(100000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_post_introduces_the_device);
  RUN_TEST(test_hello_never_carries_a_secret);
  RUN_TEST(test_hello_without_a_key_has_no_proof);
  RUN_TEST(test_no_post_without_token_or_host);
  RUN_TEST(test_success_confirms_and_drops_what_was_sent);
  RUN_TEST(test_failed_hello_is_repeated);
  RUN_TEST(test_retry_times_follow_the_status);
  RUN_TEST(test_bad_batch_is_thrown_away);
  RUN_TEST(test_failures_reach_the_reports);
  RUN_TEST(test_too_large_batch_shrinks);
  RUN_TEST(test_sealed_settings_start_a_trial);
  RUN_TEST(test_settings_not_meant_for_us_are_ignored);
  RUN_TEST(test_settings_in_an_error_reply_do_not_count);
  RUN_TEST(test_replayed_settings_are_refused);
  RUN_TEST(test_trial_ends_after_three_minutes);
  RUN_TEST(test_signed_offer_is_handed_out_once);
  RUN_TEST(test_forged_offer_is_ignored);
  RUN_TEST(test_unproven_firmware_takes_nothing);
  RUN_TEST(test_help_reasons);
  RUN_TEST(test_paused_or_disabled_device_just_waits);
  RUN_TEST(test_success_clears_the_trouble);
  RUN_TEST(test_no_help_without_a_key_or_during_a_trial);
  RUN_TEST(test_help_repeats_after_10_to_30_seconds);
  RUN_TEST(test_help_request_is_signed_and_always_new);
  RUN_TEST(test_ready_reply_brings_the_settings_back);
  RUN_TEST(test_reply_counts_once_and_only_to_the_last_request);
  RUN_TEST(test_paused_reply_waits_five_minutes);
  RUN_TEST(test_moved_server_is_tried_then_saved);
  RUN_TEST(test_wrong_new_address_is_given_up_after_a_minute);
  RUN_TEST(test_same_address_changes_nothing);
  return UNITY_END();
}
