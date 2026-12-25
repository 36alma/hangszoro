#pragma once
#include "Fake.h"
enum esp_reset_reason_t {
  ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT,
  ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT
};
inline esp_reset_reason_t esp_reset_reason() { return (esp_reset_reason_t)fake::resetReason; }
[[noreturn]] inline void esp_restart() { throw fake::Restarted(); }
inline uint32_t esp_get_free_internal_heap_size() { return fake::heapInternal; }
