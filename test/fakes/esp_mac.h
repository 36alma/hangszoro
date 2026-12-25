#pragma once
#include <cstring>
#include "Fake.h"
#include "esp_err.h"
enum esp_mac_type_t { ESP_MAC_WIFI_STA };
inline esp_err_t esp_read_mac(uint8_t* out, esp_mac_type_t) { return memcpy(out, fake::mac, 6), ESP_OK; }
