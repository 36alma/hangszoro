#pragma once
#include "../FakeNetwork.h"

struct ip_addr_t {
  std::string text;
};
inline int ipaddr_aton(const char* text, ip_addr_t* out) { return out->text = text, 1; }

using esp_ping_handle_t = void*;
constexpr uint32_t ESP_PING_COUNT_INFINITE = 0;
enum esp_ping_profile_t { ESP_PING_PROF_TIMEGAP };
struct esp_ping_config_t {
  uint32_t count, task_prio;
  ip_addr_t target_addr;
};
#define ESP_PING_DEFAULT_CONFIG() {5, 2, {}}
struct esp_ping_callbacks_t {
  void* cb_args;
  void (*on_ping_success)(esp_ping_handle_t, void*);
  void (*on_ping_timeout)(esp_ping_handle_t, void*);
  void (*on_ping_end)(esp_ping_handle_t, void*);
};
namespace fake {
inline esp_ping_callbacks_t pingCallbacks;
inline std::string pingTarget;
inline uint32_t pingMs = 4;
}  // namespace fake
inline esp_err_t esp_ping_new_session(const esp_ping_config_t* config, const esp_ping_callbacks_t* callbacks, esp_ping_handle_t* out) {
  fake::pingCallbacks = *callbacks;
  fake::pingTarget = config->target_addr.text;
  *out = &fake::pingCallbacks;
  return ESP_OK;
}
inline esp_err_t esp_ping_start(esp_ping_handle_t) { return fake::pings++, ESP_OK; }
inline esp_err_t esp_ping_stop(esp_ping_handle_t) { return fake::pings--, ESP_OK; }
inline esp_err_t esp_ping_delete_session(esp_ping_handle_t) { return ESP_OK; }
inline esp_err_t esp_ping_get_profile(esp_ping_handle_t, esp_ping_profile_t, void* out, uint32_t) {
  return *static_cast<uint32_t*>(out) = fake::pingMs, ESP_OK;
}
