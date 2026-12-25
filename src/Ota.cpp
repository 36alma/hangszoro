#include "Ota.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClient.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#include <memory>

#include "version.h"

// A core ezt kérdezi meg induláskor: ne jelölje magától jónak az új verziót, azt mi igazoljuk.
extern "C" bool verifyRollbackLater() { return true; }

namespace {
// A szerver ebből olvassa ki a feltöltött fájl verzióját. A volatile olvasás miatt a fordító nem
// egyszerűsítheti el: a teljes szövegnek benne kell maradnia a fájlban.
const char kMarker[] = "HANGSZORO_FW=" HANGSZORO_VERSION ";";
constexpr const char* kTarget = "ota";
constexpr const char* kTries = "ota_n";
constexpr int kMaxTries = 3;
constexpr size_t kChunk = 4096;
constexpr uint32_t kStallMs = 15000;  // ennyi adatmentes idő után megszakadtnak vesszük a letöltést

std::string gTarget;

bool pendingVerify() {
  esp_ota_img_states_t state;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
         state == ESP_OTA_IMG_PENDING_VERIFY;
}
}  // namespace

const char* ota::version() {
  static const std::string text = [] {
    std::string found;
    const volatile char* next = kMarker;
    while (*next != '=') next++;
    for (next++; *next != ';'; next++) found += *next;
    return found;
  }();
  return text.c_str();
}

const std::string& ota::target() { return gTarget; }

ota::State ota::begin(Storage& nvs) {
  bool known = nvs.read(kTarget, gTarget) && !gTarget.empty();
  if (!known && !pendingVerify()) return State::kIdle;
  if (known && gTarget != version()) return State::kReverted;
  gTarget = version();
  std::string tries;
  int count = nvs.read(kTries, tries) ? atoi(tries.c_str()) + 1 : 1;
  if (count > kMaxTries) rollBack();
  nvs.write(kTries, std::to_string(count));
  return State::kUnproven;
}

void ota::forget(Storage& nvs) {
  nvs.erase(kTarget);
  nvs.erase(kTries);
  gTarget.clear();
}

void ota::prove(Storage& nvs) {
  esp_ota_mark_app_valid_cancel_rollback();
  forget(nvs);
}

void ota::rollBack() {
  esp_ota_mark_app_invalid_rollback_and_reboot();
  // csak akkor jutunk ide, ha a bootloader nem tudta: a másik partíción az előző verzió van
  esp_ota_set_boot_partition(esp_ota_get_next_update_partition(nullptr));
  esp_restart();
}

bool ota::install(Storage& nvs, const Offer& offer, const Settings& settings, const std::function<bool(int)>& progress,
                  std::string& error) {
  const esp_partition_t* partition = esp_ota_get_next_update_partition(nullptr);
  std::unique_ptr<uint8_t[]> chunk(new (std::nothrow) uint8_t[kChunk]);
  if (!partition || offer.size > partition->size) return error = "nem fér el", false;
  if (!chunk) return error = "kevés a memória", false;

  NetworkClient client;
  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(5000);
  http.begin(client, settings.host.c_str(), settings.port, "/api/device/firmware");
  http.addHeader("Authorization", ("Bearer " + settings.token).c_str());
  int status = http.GET();
  if (status != HTTP_CODE_OK) return error = "a letöltés nem indult el (" + std::to_string(status) + ")", false;
  if (http.getSize() != (int)offer.size) return error = "más méretű fájl érkezett", false;

  esp_ota_handle_t handle = 0;
  if (esp_ota_begin(partition, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) return error = "a tárhely nem írható", false;
  mbedtls_sha256_context hash;
  mbedtls_sha256_init(&hash);
  mbedtls_sha256_starts(&hash, 0);
  NetworkClient& stream = http.getStream();
  size_t done = 0;
  uint32_t lastData = millis();
  while (done < offer.size && error.empty()) {
    size_t wanted = std::min(kChunk, (size_t)offer.size - done);
    int got = stream.available() ? stream.read(chunk.get(), wanted) : 0;
    if (got > 0) {
      lastData = millis();
      mbedtls_sha256_update(&hash, chunk.get(), got);
      if (esp_ota_write(handle, chunk.get(), got) != ESP_OK) error = "a tárhely nem írható";
      done += got;
    } else if (!stream.connected() || millis() - lastData > kStallMs) {
      error = "megszakadt a letöltés";
    }
    // 100%-ot csak az ellenőrzés után jelentünk
    if (error.empty() && !progress(std::min<int>(99, (uint64_t)done * 100 / offer.size))) error = "közben megszólalt a hang";
    vTaskDelay(1);
  }
  http.end();
  uint8_t digest[32];
  mbedtls_sha256_finish(&hash, digest);
  mbedtls_sha256_free(&hash);
  if (error.empty() && provision::hex(std::string(reinterpret_cast<char*>(digest), sizeof digest)) != offer.sha256)
    error = "sérült a letöltött fájl";
  if (!error.empty()) {
    esp_ota_abort(handle);
    return false;
  }
  if (esp_ota_end(handle) != ESP_OK) return error = "érvénytelen firmware", false;
  // előbb a jegyzet, aztán a váltás: ha közben elmegy az áram, legfeljebb sikertelennek látszik
  nvs.erase(kTries);
  if (!nvs.write(kTarget, offer.version) || esp_ota_set_boot_partition(partition) != ESP_OK) {
    forget(nvs);
    return error = "az átváltás nem sikerült", false;
  }
  return true;
}
