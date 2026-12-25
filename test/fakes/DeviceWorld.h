#pragma once
// A Device.cpp tesztjeihez: egy teljes hangszóró, ki-be kapcsolható árammal. A Device.cpp után kell befordítani.

#include <new>

#include "ServerSide.h"
#include "Testing.h"
#include "esp_ota_ops.h"

// Áram: a memória tartalma elvész, az NVS és a fájlok megmaradnak. Utána lefut a setup() hálózati része.
static void powerOn() {
  gOnline = false;
  linkTick(0);  // a linkTick() belső jegyzete is alaphelyzetbe kerül
  WiFi.listener = nullptr;
  gOta = ota::State::kIdle;
  gConfig.~DeviceConfig();
  new (&gConfig) DeviceConfig(gNvs, gFiles);
  gMe = Identity();
  gRssi = gRssiMin = 1;
  gDisconnects = gPingLost = 0;
  gLastReason = kNone;
  gOfflineSince = 0;
  gPing.take();
  for (auto& watched : gWatched) watched = nullptr;
  gRtt = gOtaPct = kNone;
  gLastRecord = gLastSample = gJoinedAt = 0;
  gSecondWifi = gUdpOpen = gRejected = false;
  gLine.clear();
  gServerHost = "";
  gServerPort = 0;
  gServerVersion = 0;
  gStats.~Stats();
  new (&gStats) Stats();
  fake::us = 0;
  fake::tasks.clear();
  fake::requests.clear();
  fake::udpSent.clear();
  fake::wifi.joins.clear();
  device::begin();
  device::start();
}

// Vadonatúj hangszóró, üres tárhellyel.
static void factoryNew() {
  fake::resetBase();
  fake::resetNetwork();
  fake::nvs.clear();
  fake::nvsFails = false;
  fake::files.clear();
  fake::mounts = true;
  fake::formatted = false;
  fake::diskFree = 1000000;
  fake::ota = fake::Ota();
}

// Beállított hangszóró, kulccsal és tokennel.
static void configure() {
  powerOn();
  gConfig.change([](Settings& s) {
    s.ssid = "Regi", s.pass = "TITOKjelszo", s.host = "10.0.0.5", s.token = "TITOKtoken";
    s.key = provision::hex(server::speaker().key);
  });
  powerOn();
}

static void wifiUp() {
  fake::wifi.connected = true;
  WiFi.listener(ARDUINO_EVENT_WIFI_STA_GOT_IP, {});
}
[[maybe_unused]] static void wifiDown(uint8_t reason = 200) {
  fake::wifi.connected = false;
  arduino_event_info_t info = {};
  info.wifi_sta_disconnected.reason = reason;
  WiFi.listener(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, info);
}

// A hálózati taszk futtatása ennyi ideig; igaz, ha közben újraindította magát.
static bool runFor(uint32_t ms) { return fake::run(task, (int)(ms / 20) + 1); }

// Minden kérésre 200, és mellé az `extra` (pl. új beállítás).
static void serverAnswers(const std::string& extra = "") {
  fake::server = [extra](const fake::HttpRequest&) { return fake::HttpResponse{200, "{\"ok\":true" + extra + "}"}; };
}

// Az összes elküldött esemény, szövegként.
[[maybe_unused]] static std::string sentEvents() {
  std::string all;
  for (const fake::HttpRequest& request : fake::requests) {
    JsonDocument json;
    if (deserializeJson(json, request.body)) continue;
    for (JsonObject event : json["events"].as<JsonArray>()) {
      std::string line;
      serializeJson(event, line);
      all += line + "\n";
    }
  }
  return all;
}
