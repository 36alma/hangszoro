// src/Ota.cpp: letöltés, ellenőrzés, az új verzió próbaideje, visszaállás.
#include <regex>
#include <vector>

#include "Testing.h"

#include "../../src/Ota.cpp"
#include "../../src/Platform.cpp"
#include "../../src/Provision.cpp"
#include "FakeNetwork.h"
#include "MemoryStorage.h"

static MemoryStorage nvs;
static Settings settings;
static Offer offer;
static std::string image, error;
static std::vector<int> progress;

static bool install(const std::function<bool(int)>& onProgress = [](int p) { return progress.push_back(p), true; }) {
  error.clear();
  return ota::install(nvs, offer, settings, onProgress, error);
}
// Sikertelen telepítés: a régi firmware marad az indítandó, és a következő indulás nem lát félbehagyott frissítést.
static void fails(const char* expected) {
  TEST_ASSERT_FALSE(install());
  CHECK_TEXT(expected, error);
  TEST_ASSERT_EQUAL(0, fake::ota.boot);
  TEST_ASSERT_FALSE(fake::ota.open);
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kIdle);
}

void setUp() {
  fake::resetBase();
  fake::resetNetwork();
  fake::ota = fake::Ota();
  nvs = MemoryStorage();
  ota::forget(nvs);
  progress.clear();
  settings = Settings();
  settings.host = "10.0.0.5";
  settings.port = 8766;
  settings.token = "titok";
  image.clear();
  for (int i = 0; i < 20000; i++) image += (char)(i * 7 % 251);
  offer = Offer{"9.9.9", provision::hex(platform::sha256(image)), (uint32_t)image.size()};
  fake::server = [](const fake::HttpRequest&) { return fake::HttpResponse{200, image}; };
}
void tearDown() {}

// ---------- verzió ----------

void test_version_comes_from_version_h() { CHECK_TEXT(HANGSZORO_VERSION, ota::version()); }

void test_version_format_is_what_the_server_accepts() {
  TEST_ASSERT_TRUE_MESSAGE(std::regex_match(HANGSZORO_VERSION, std::regex("(0|[1-9][0-9]*)(\\.(0|[1-9][0-9]*)){2}")), HANGSZORO_VERSION);
  TEST_ASSERT_LESS_OR_EQUAL(32, strlen(HANGSZORO_VERSION));
}

void test_core_must_not_approve_the_new_firmware_by_itself() { TEST_ASSERT_TRUE(verifyRollbackLater()); }

// ---------- letöltés ----------

void test_install_writes_the_whole_image_and_switches() {
  TEST_ASSERT_TRUE_MESSAGE(install(), error.c_str());
  TEST_ASSERT_TRUE(fake::ota.partitions[1].content == image);
  TEST_ASSERT_EQUAL(1, fake::ota.boot);
  CHECK_TEXT("regi", fake::ota.partitions[0].content);  // a futó verzió érintetlen
  CHECK_TEXT("9.9.9", nvs.items["ota"]);
  TEST_ASSERT_EQUAL(1, fake::requests.size());
  const fake::HttpRequest& request = fake::requests[0];
  CHECK_TEXT("GET", request.method);
  CHECK_TEXT("10.0.0.5", request.host);
  TEST_ASSERT_EQUAL(8766, request.port);
  CHECK_TEXT("/api/device/firmware", request.path);
  CHECK_TEXT("Bearer titok", request.headers.at("Authorization"));
}

void test_progress_grows_but_never_claims_100() {
  install();
  TEST_ASSERT_FALSE(progress.empty());
  for (size_t i = 1; i < progress.size(); i++) TEST_ASSERT_TRUE(progress[i - 1] <= progress[i]);
  TEST_ASSERT_EQUAL(99, progress.back());
}

void test_too_large_image_is_not_even_downloaded() {
  offer.size = fake::ota.partitions[1].size + 1;
  fails("nem fér el");
  TEST_ASSERT_EQUAL(0, fake::requests.size());
  fake::ota.noPartition = true;
  offer.size = 1;
  fails("nem fér el");
}

void test_http_errors() {
  fake::server = [](const fake::HttpRequest&) { return fake::HttpResponse{404, "nincs"}; };
  fails("a letöltés nem indult el (404)");
  fake::server = nullptr;
  fails("a letöltés nem indult el (-1)");
}

void test_different_size_is_refused() {
  offer.size--;
  fails("más méretű fájl érkezett");
}

void test_damaged_image_is_refused() {
  fake::server = [](const fake::HttpRequest&) {
    std::string damaged = image;
    damaged[12345] ^= 1;
    return fake::HttpResponse{200, damaged};
  };
  fails("sérült a letöltött fájl");
  TEST_ASSERT_TRUE(fake::ota.aborted);
}

void test_broken_download_is_noticed() {
  fake::server = [](const fake::HttpRequest&) { return fake::HttpResponse{200, image.substr(0, 9000), (int)image.size()}; };
  fails("megszakadt a letöltés");
}

void test_stalled_download_gives_up_after_15_seconds() {
  fake::server = [](const fake::HttpRequest&) { return fake::HttpResponse{200, image.substr(0, 9000), (int)image.size(), true}; };
  fails("megszakadt a letöltés");
  TEST_ASSERT_TRUE(fake::ms() > 15000 && fake::ms() < 16000);
}

void test_sound_interrupts_the_download() {
  int calls = 0;
  TEST_ASSERT_FALSE(install([&](int) { return ++calls < 3; }));
  CHECK_TEXT("közben megszólalt a hang", error);
  TEST_ASSERT_TRUE(fake::ota.aborted);
  TEST_ASSERT_EQUAL(0, fake::ota.boot);
}

void test_flash_errors() {
  fake::ota.beginFails = true;
  fails("a tárhely nem írható");
  fake::ota = fake::Ota();
  fake::ota.writeFails = true;
  fails("a tárhely nem írható");
  fake::ota = fake::Ota();
  fake::ota.endFails = true;
  fails("érvénytelen firmware");
  fake::ota = fake::Ota();
  fake::ota.bootFails = true;
  fails("az átváltás nem sikerült");
  fake::ota = fake::Ota();
  nvs.broken = true;
  TEST_ASSERT_FALSE(install());
  CHECK_TEXT("az átváltás nem sikerült", error);
  TEST_ASSERT_EQUAL(0, fake::ota.boot);
}

// ---------- az új verzió próbaideje ----------

void test_ordinary_boot_is_idle() {
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kIdle);
  TEST_ASSERT_EQUAL(0, nvs.writes);
}

void test_new_version_is_unproven_until_the_server_answers() {
  nvs.items["ota"] = ota::version();
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kUnproven);
  CHECK_TEXT(ota::version(), ota::target());
  ota::prove(nvs);
  TEST_ASSERT_TRUE(fake::ota.markedValid);
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kIdle);
  TEST_ASSERT_TRUE(nvs.items.empty());
}

void test_pending_image_is_unproven_even_without_a_note() {
  fake::ota.pendingVerify = true;
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kUnproven);
  CHECK_TEXT(ota::version(), ota::target());
}

void test_crashing_version_is_rolled_back_after_three_boots() {
  nvs.items["ota"] = ota::version();
  for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kUnproven);
  TEST_ASSERT_TRUE(fake::restarts([] { ota::begin(nvs); }));
  TEST_ASSERT_TRUE(fake::ota.markedInvalid);
  TEST_ASSERT_EQUAL(1, fake::ota.boot);
}

void test_old_version_knows_that_the_new_one_failed() {
  nvs.items["ota"] = "9.9.9";
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kReverted);
  CHECK_TEXT("9.9.9", ota::target());
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kReverted);  // amíg a szerver nem tud róla
  ota::forget(nvs);
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kIdle);
}

void test_roll_back_works_without_bootloader_support() {
  fake::ota.canRollBack = false;
  TEST_ASSERT_TRUE(fake::restarts([] { ota::rollBack(); }));
  TEST_ASSERT_EQUAL(1, fake::ota.boot);
}

void test_each_update_gets_its_own_three_boots() {
  nvs.items["ota_n"] = "3";
  TEST_ASSERT_TRUE(install());
  nvs.items["ota"] = ota::version();
  TEST_ASSERT_TRUE(ota::begin(nvs) == ota::State::kUnproven);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_version_comes_from_version_h);
  RUN_TEST(test_version_format_is_what_the_server_accepts);
  RUN_TEST(test_core_must_not_approve_the_new_firmware_by_itself);
  RUN_TEST(test_install_writes_the_whole_image_and_switches);
  RUN_TEST(test_progress_grows_but_never_claims_100);
  RUN_TEST(test_too_large_image_is_not_even_downloaded);
  RUN_TEST(test_http_errors);
  RUN_TEST(test_different_size_is_refused);
  RUN_TEST(test_damaged_image_is_refused);
  RUN_TEST(test_broken_download_is_noticed);
  RUN_TEST(test_stalled_download_gives_up_after_15_seconds);
  RUN_TEST(test_sound_interrupts_the_download);
  RUN_TEST(test_flash_errors);
  RUN_TEST(test_ordinary_boot_is_idle);
  RUN_TEST(test_new_version_is_unproven_until_the_server_answers);
  RUN_TEST(test_pending_image_is_unproven_even_without_a_note);
  RUN_TEST(test_crashing_version_is_rolled_back_after_three_boots);
  RUN_TEST(test_old_version_knows_that_the_new_one_failed);
  RUN_TEST(test_roll_back_works_without_bootloader_support);
  RUN_TEST(test_each_update_gets_its_own_three_boots);
  return UNITY_END();
}
