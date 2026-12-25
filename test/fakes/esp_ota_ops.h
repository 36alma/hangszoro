#pragma once
// Két programpartíció. A `running` fut, a `boot` indul legközelebb.
#include <string>

#include "Fake.h"
#include "esp_err.h"

struct esp_partition_t {
  uint32_t size;
  std::string content;
};
enum esp_ota_img_states_t { ESP_OTA_IMG_NEW, ESP_OTA_IMG_PENDING_VERIFY, ESP_OTA_IMG_VALID };
using esp_ota_handle_t = uint32_t;
constexpr size_t OTA_WITH_SEQUENTIAL_WRITES = 0xfffffffe;

namespace fake {
struct Ota {
  esp_partition_t partitions[2] = {{3342336, "regi"}, {3342336, "masik"}};
  int running = 0, boot = 0;
  bool pendingVerify = false;
  bool canRollBack = true;       // a bootloader vissza tud állni
  bool noPartition = false, beginFails = false, writeFails = false, endFails = false, bootFails = false;
  bool open = false, aborted = false, markedValid = false, markedInvalid = false;
};
inline Ota ota;
}  // namespace fake

inline const esp_partition_t* esp_ota_get_running_partition() { return &fake::ota.partitions[fake::ota.running]; }
inline const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) {
  return fake::ota.noPartition ? nullptr : &fake::ota.partitions[1 - fake::ota.running];
}
inline esp_err_t esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* state) {
  return *state = fake::ota.pendingVerify ? ESP_OTA_IMG_PENDING_VERIFY : ESP_OTA_IMG_VALID, ESP_OK;
}
inline esp_err_t esp_ota_begin(const esp_partition_t* partition, size_t, esp_ota_handle_t* handle) {
  if (fake::ota.beginFails) return ESP_FAIL;
  const_cast<esp_partition_t*>(partition)->content.clear();
  fake::ota.open = true;
  return *handle = 1, ESP_OK;
}
inline esp_err_t esp_ota_write(esp_ota_handle_t, const void* data, size_t size) {
  if (fake::ota.writeFails) return ESP_FAIL;
  fake::ota.partitions[1 - fake::ota.running].content.append(static_cast<const char*>(data), size);
  return ESP_OK;
}
inline esp_err_t esp_ota_end(esp_ota_handle_t) { return fake::ota.open = false, fake::ota.endFails ? ESP_FAIL : ESP_OK; }
inline esp_err_t esp_ota_abort(esp_ota_handle_t) { return fake::ota.open = false, fake::ota.aborted = true, ESP_OK; }
inline esp_err_t esp_ota_set_boot_partition(const esp_partition_t* partition) {
  if (fake::ota.bootFails) return ESP_FAIL;
  return fake::ota.boot = (int)(partition - fake::ota.partitions), ESP_OK;
}
inline esp_err_t esp_ota_mark_app_valid_cancel_rollback() {
  return fake::ota.markedValid = true, fake::ota.pendingVerify = false, ESP_OK;
}
inline esp_err_t esp_ota_mark_app_invalid_rollback_and_reboot() {
  fake::ota.markedInvalid = true;
  if (!fake::ota.canRollBack) return ESP_FAIL;
  fake::ota.boot = 1 - fake::ota.running;
  throw fake::Restarted();
}
