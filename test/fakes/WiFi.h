#pragma once
#include "FakeNetwork.h"

enum wl_status_t { WL_IDLE_STATUS = 0, WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
enum wifi_mode_t { WIFI_OFF, WIFI_STA };
enum wifi_err_reason_t { WIFI_REASON_BEACON_TIMEOUT = 200, WIFI_REASON_NO_AP_FOUND = 201 };
enum wifi_power_t { WIFI_POWER_8_5dBm = 34 };
enum arduino_event_id_t { ARDUINO_EVENT_WIFI_STA_CONNECTED, ARDUINO_EVENT_WIFI_STA_DISCONNECTED, ARDUINO_EVENT_WIFI_STA_GOT_IP };
struct arduino_event_info_t {
  struct { uint8_t reason; } wifi_sta_disconnected;
};
using WiFiEventSysCb = void (*)(arduino_event_id_t, arduino_event_info_t);

struct FakeWiFi {
  WiFiEventSysCb listener = nullptr;

  wl_status_t status() { return fake::wifi.connected ? WL_CONNECTED : WL_DISCONNECTED; }
  int RSSI() { return fake::wifi.rssi; }
  int channel() { return fake::wifi.channel; }
  String BSSIDstr() { return fake::wifi.bssid.c_str(); }
  IPAddress localIP() { return address(fake::wifi.connected ? fake::wifi.ip : ""); }
  IPAddress gatewayIP() { return address(fake::wifi.gateway); }
  IPAddress broadcastIP() { return address(fake::wifi.broadcast); }
  void begin(const char* ssid, const char* password) { fake::wifi.joins.push_back({ssid, password}); }
  void persistent(bool on) { fake::wifi.persistent = on; }
  void onEvent(WiFiEventSysCb callback) { listener = callback; }
  void mode(wifi_mode_t mode) { fake::wifi.mode = mode; }
  void setHostname(const char* name) { fake::wifi.hostname = name; }
  void setAutoReconnect(bool on) { fake::wifi.autoReconnect = on; }
  void setSleep(bool on) { fake::wifi.sleep = on; }
  void setTxPower(wifi_power_t power) { fake::wifi.txPower = power; }
  void disconnect() { fake::wifi.disconnects++; }
  void config(IPAddress ip, IPAddress gateway, IPAddress mask, IPAddress dns) {
    fake::wifi.config = std::string(ip.toString().c_str()) + " " + gateway.toString().c_str() + " " +
                        mask.toString().c_str() + " " + dns.toString().c_str();
  }
  const char* disconnectReasonName(wifi_err_reason_t reason) { return reason == 200 ? "BEACON_TIMEOUT" : "UNKNOWN"; }

 private:
  static IPAddress address(const std::string& text) {
    IPAddress ip;
    ip.fromString(text.c_str());
    return ip;
  }
};
inline FakeWiFi WiFi;
