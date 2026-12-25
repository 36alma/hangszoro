#pragma once
// Alapértékek egy üres hangszóróhoz. A saját beállítás (DeviceConfig) felülírja őket.

#define CFG_DEVICE_NAME "Hangszoro"
#define CFG_DEVICE_HOSTNAME "hangszoro"

#define CFG_WIFI_SSID ""
#define CFG_WIFI_PASSWORD ""

// Üres cím: a hálózattól (DHCP) kap címet. Így egy teljesen üres hangszóróhoz is elég a Wi-Fi és a kulcs.
#define CFG_NET_IP ""
#define CFG_NET_MASK ""
#define CFG_NET_GATEWAY ""
#define CFG_NET_DNS ""

#define CFG_ENDPOINT_HOST "192.168.1.10"
#define CFG_ENDPOINT_PORT 8766
#define CFG_ENDPOINT_PATH "/api/mixer/stream"
#define CFG_ENDPOINT_TOKEN ""

#ifndef CFG_I2S_BCK  // az env:c3 a saját tűit a platformio.ini-ben adja meg
#define CFG_I2S_BCK 15
#define CFG_I2S_LRCK 17
#define CFG_I2S_DIN 16
#endif
#define CFG_I2S_LSBJUSTIFIED true  // Philips I2S helyett left-justified (nincs 1 bites eltolás a LRCK élhez képest)

// OLED debug kijelző (SH1106, I2C), csak a dev buildben használt.
#define CFG_OLED_SDA 8
#define CFG_OLED_SCL 18

#define CFG_BUFFER_MS 500
#define CFG_PREBUFFER_MS 150
