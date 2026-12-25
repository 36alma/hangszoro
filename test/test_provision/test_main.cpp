// src/Provision.cpp: kulcs, aláírás, lezárt doboz. A várt értékek a szerverrel közös minták (ESP32_PROTOKOLL 11. pont).
#include "Testing.h"

#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"
#include "ServerSide.h"

static Identity me;
static const std::string kNonce = "ffeeddccbbaa99887766554433221100";
static const std::string kPlain = "{\"ip\":\"172.16.125.3\",\"token\":\"minta-token\",\"ssid2\":\"Tartalék\"}";

void setUp() { me = server::speaker(); }
void tearDown() {}

static bool opens(const Identity& who, const std::string& nonce, const std::string& sealed, std::string& plain) {
  JsonDocument document;
  deserializeJson(document, sealed);
  return provision::open(who, nonce, document.as<JsonObjectConst>(), plain);
}
static std::string replaced(std::string text, const std::string& from, const std::string& to) {
  size_t at = text.find(from);
  TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, from.c_str());
  return text.replace(at, from.size(), to);
}

void test_hex_round_trip() {
  CHECK_TEXT("00ff10ab", provision::hex(std::string("\x00\xff\x10\xab", 4)));
  CHECK_TEXT(std::string("\x00\xff\x10\xab", 4), provision::unhex("00ff10ab"));
  CHECK_TEXT("", provision::hex(""));
}

void test_unhex_refuses_bad_text() {
  for (const char* bad : {"0", "0g", "zz", "00FF", "00 1"}) CHECK_TEXT("", provision::unhex(bad));
}

void test_identity_matches_the_shared_sample() {
  CHECK_TEXT("3e8004d4-55af-5947-a36a-85a096b29e0c", me.uuid);
  CHECK_TEXT("1385aa7bd71ae99246f0227effde0d045a351353084a16d2b40e95eac25c580e", provision::hex(me.key));
  TEST_ASSERT_TRUE(me.keyed());
  TEST_ASSERT_FALSE(provision::uuidFor("aa:bb:cc:dd:ee:04") == me.uuid);
}

void test_only_a_32_byte_key_counts() {
  me.key = "";
  TEST_ASSERT_FALSE(me.keyed());
  me.key = std::string(31, 'k');
  TEST_ASSERT_FALSE(me.keyed());
}

void test_proof_and_signature_match_the_shared_sample() {
  CHECK_TEXT("9f92947bb00e6a7e19642ab8d9dc3929a4e2ac5234722863b64b57df6034dab1", provision::proof(me, "9f3a1c02"));
  CHECK_TEXT("8f572cb2121f6e5edfecdab21e480a1567a035c5b5af35c562e5e6871d36021f",
             provision::sign(me.key, {"reply", kNonce, "ready", "172.16.125.10", "8766",
                                      "7b4341c076bd1c2d4b115720af5c224e70d56b021e1a5b6382be22b757aa3390"}));
}

void test_same_compares_length_and_content() {
  TEST_ASSERT_TRUE(provision::same("abc", "abc"));
  TEST_ASSERT_TRUE(provision::same("", ""));
  TEST_ASSERT_FALSE(provision::same("abc", "abd"));
  TEST_ASSERT_FALSE(provision::same("abc", "ab"));
  TEST_ASSERT_FALSE(provision::same("", "a"));
}

void test_opens_the_sample_box() {
  const std::string sealed =
      "{\"rev\":1798000000,\"n\":\"00112233445566778899aabbccddeeff\","
      "\"d\":\"pPP6ZVex4l1Sgi0EltXNmbKYU1ZcrZukBLcrUoIBS5e/Pny9YYbLaiDfKNJdb+S5+Mw3yllCG7EL/mBMN7wO\","
      "\"m\":\"7b4341c076bd1c2d4b115720af5c224e70d56b021e1a5b6382be22b757aa3390\"}";
  std::string plain;
  TEST_ASSERT_TRUE(opens(me, kNonce, sealed, plain));
  CHECK_TEXT(kPlain, plain);
  CHECK_TEXT(sealed, server::box(me, 1798000000u, kPlain, kNonce));  // a tesztek szervere is ugyanígy zár
}

void test_box_length_does_not_matter() {
  for (size_t size : {0, 1, 2, 3, 31, 32, 33, 64, 500}) {
    std::string text(size, 'x'), plain;
    TEST_ASSERT_TRUE(opens(me, "", server::box(me, 5, text), plain));
    CHECK_TEXT(text, plain);
  }
}

void test_forged_box_stays_closed() {
  const std::string good = server::box(me, 7, kPlain, kNonce);
  std::string plain = "érintetlen";
  TEST_ASSERT_FALSE(opens(me, "", good, plain));                                        // más kérésre szólt
  TEST_ASSERT_FALSE(opens(me, kNonce, replaced(good, "\"rev\":7", "\"rev\":8"), plain));  // átírt sorszám
  TEST_ASSERT_FALSE(opens(me, kNonce, replaced(good, "\"n\":\"00", "\"n\":\"01"), plain));
  TEST_ASSERT_FALSE(opens(me, kNonce, replaced(good, "\"d\":\"", "\"d\":\"AAAA"), plain));
  TEST_ASSERT_FALSE(opens(me, kNonce, replaced(good, "\"m\":\"", "\"m\":\"0"), plain));
  TEST_ASSERT_FALSE(opens(me, kNonce, replaced(good, "\"rev\":7,", ""), plain));
  TEST_ASSERT_FALSE(opens(me, kNonce, replaced(good, "\"rev\":7", "\"rev\":-7"), plain));
  TEST_ASSERT_FALSE(opens(me, kNonce, "{}", plain));
  Identity other{"aa:bb:cc:dd:ee:04", provision::uuidFor("aa:bb:cc:dd:ee:04"), ""};
  other.key = provision::deviceKey(server::kEnrollKey, other.uuid);
  TEST_ASSERT_FALSE(opens(other, kNonce, good, plain));  // másik hangszórónak szólt
  me.key.clear();
  TEST_ASSERT_FALSE(opens(me, kNonce, good, plain));
  CHECK_TEXT("érintetlen", plain);
}

void test_bad_base64_is_refused() {
  std::string plain;
  for (const char* bad : {"abc", "ab*d", "a===", "====", "ab=c", "ab==abcd"})
    TEST_ASSERT_FALSE_MESSAGE(opens(me, "", std::string("{\"rev\":1,\"n\":\"00\",\"m\":\"00\",\"d\":\"") + bad + "\"}", plain), bad);
}

void test_help_request_matches_the_shared_sample() {
  std::string request = provision::helpRequest(me, "1.0.0", "expired", 7, kNonce);
  JsonDocument json;
  TEST_ASSERT_FALSE(deserializeJson(json, request));
  TEST_ASSERT_EQUAL(2, json["v"].as<int>());
  CHECK_TEXT(me.uuid, json["uuid"].as<std::string>());
  CHECK_TEXT(me.mac, json["mac"].as<std::string>());
  CHECK_TEXT("1.0.0", json["ver"].as<std::string>());
  CHECK_TEXT("expired", json["reason"].as<std::string>());
  TEST_ASSERT_EQUAL(7, json["rev"].as<int>());
  CHECK_TEXT(kNonce, json["nonce"].as<std::string>());
  CHECK_TEXT("80da2ea45f7931c237ae0f25e10b77f4bec8933fa3a1e0c02d7b1f921057402c", json["sig"].as<std::string>());
}

void test_help_request_fits_into_the_datagram_limit() {
  std::string longest = provision::helpRequest(me, std::string(32, '9'), "ip_mismatch", 4294967295u, kNonce);
  TEST_ASSERT_LESS_OR_EQUAL(512, longest.size());
}

void test_reads_a_signed_reply() {
  JsonDocument document;
  HelpReply reply;
  std::string sealed = server::box(me, 7, kPlain, kNonce);
  TEST_ASSERT_TRUE(provision::readReply(me, kNonce, server::reply(me, kNonce, "ready", "10.0.0.5", 8766, sealed), document, reply));
  CHECK_TEXT("ready", reply.status);
  CHECK_TEXT("10.0.0.5", reply.host);
  TEST_ASSERT_EQUAL(8766, reply.port);
  std::string plain;
  TEST_ASSERT_TRUE(provision::open(me, kNonce, document["box"], plain));
  TEST_ASSERT_TRUE(provision::readReply(me, kNonce, server::reply(me, kNonce, "waiting", "10.0.0.5", 8766), document, reply));
}

void test_forged_reply_is_refused() {
  JsonDocument document;
  HelpReply reply;
  const std::string good = server::reply(me, kNonce, "here", "10.0.0.5", 8766);
  auto reads = [&](const std::string& nonce, const std::string& text) {
    return provision::readReply(me, nonce, text, document, reply);
  };
  TEST_ASSERT_TRUE(reads(kNonce, good));
  TEST_ASSERT_FALSE(reads("", good));
  TEST_ASSERT_FALSE(reads("más", good));
  TEST_ASSERT_FALSE(reads(kNonce, replaced(good, "10.0.0.5", "10.0.0.6")));
  TEST_ASSERT_FALSE(reads(kNonce, replaced(good, "8766", "8767")));
  TEST_ASSERT_FALSE(reads(kNonce, replaced(good, "here", "ready")));
  TEST_ASSERT_FALSE(reads(kNonce, "nem json"));
  TEST_ASSERT_FALSE(reads(kNonce, "{}"));
  me.key.clear();
  TEST_ASSERT_FALSE(reads(kNonce, good));
}

void test_reads_the_sample_offer() {
  JsonDocument json;
  deserializeJson(json, "{\"version\":\"1.1.0\",\"size\":1340368,"
                        "\"sha256\":\"3d10c78f4bb49f1d44da7e210e375ac301a8eeb00763b1041463a61a323cb791\","
                        "\"sig\":\"e6fa27f842b0b840c2214e254e6a396823a05f12900f332263cdca31fc29468a\"}");
  Offer offer;
  TEST_ASSERT_TRUE(provision::readOffer(me, json.as<JsonObjectConst>(), offer));
  CHECK_TEXT("1.1.0", offer.version);
  TEST_ASSERT_EQUAL_UINT32(1340368, offer.size);
  CHECK_TEXT("3d10c78f4bb49f1d44da7e210e375ac301a8eeb00763b1041463a61a323cb791", offer.sha256);
}

void test_forged_offer_is_refused() {
  const std::string good = server::offer(me, "1.1.0", 1000, "abcd");
  auto reads = [](const std::string& text) {
    JsonDocument json;
    deserializeJson(json, text);
    Offer offer;
    bool ok = provision::readOffer(me, json.as<JsonObjectConst>(), offer);
    TEST_ASSERT_EQUAL(ok, offer.valid());  // elutasításnál az ajánlat üres marad
    return ok;
  };
  TEST_ASSERT_TRUE(reads(good));
  TEST_ASSERT_FALSE(reads(replaced(good, "1.1.0", "1.1.1")));
  TEST_ASSERT_FALSE(reads(replaced(good, "1000", "1001")));
  TEST_ASSERT_FALSE(reads(replaced(good, "abcd", "abce")));
  TEST_ASSERT_FALSE(reads(server::offer(me, "1.1.0", 0, "abcd")));
  TEST_ASSERT_FALSE(reads("{}"));
  me.key.clear();
  TEST_ASSERT_FALSE(reads(good));
}

void test_self_test_passes() { TEST_ASSERT_TRUE(provision::selfTest()); }

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_hex_round_trip);
  RUN_TEST(test_unhex_refuses_bad_text);
  RUN_TEST(test_identity_matches_the_shared_sample);
  RUN_TEST(test_only_a_32_byte_key_counts);
  RUN_TEST(test_proof_and_signature_match_the_shared_sample);
  RUN_TEST(test_same_compares_length_and_content);
  RUN_TEST(test_opens_the_sample_box);
  RUN_TEST(test_box_length_does_not_matter);
  RUN_TEST(test_forged_box_stays_closed);
  RUN_TEST(test_bad_base64_is_refused);
  RUN_TEST(test_help_request_matches_the_shared_sample);
  RUN_TEST(test_help_request_fits_into_the_datagram_limit);
  RUN_TEST(test_reads_a_signed_reply);
  RUN_TEST(test_forged_reply_is_refused);
  RUN_TEST(test_reads_the_sample_offer);
  RUN_TEST(test_forged_offer_is_refused);
  RUN_TEST(test_self_test_passes);
  return UNITY_END();
}
