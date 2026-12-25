#pragma once
// A main.cpp tesztjeihez: a device:: réteget a teszt adja, így csak a hanglánc fut. A main.cpp után kell befordítani.

#include <new>
#include <string>
#include <vector>

#include "FakeNetwork.h"
#include "MemoryStorage.h"
#include "Testing.h"

namespace world {
inline Settings settings;
inline std::vector<std::string> events;  // "típus: szöveg"
inline std::vector<TaskHandle_t> watched;
inline bool begun = false, started = false, rejected = false;
inline uint32_t serverVersion = 1;
inline Telemetry* telemetry = nullptr;
inline StreamMeter* streamMeter = nullptr;
inline PlayMeter* playMeter = nullptr;

// Mint az áram be: minden taszk és számláló alaphelyzetben.
inline void reset() {
  fake::resetBase();
  fake::resetNetwork();
  fake::i2s = fake::I2s();
  fake::mp3 = fake::Mp3();
  fake::ws = fake::WebSocket();
  fake::streamBufferFails = false;
  settings = Settings::defaults();
  settings.host = "10.0.0.5";
  settings.port = 8766;
  settings.token = "titok";
  events.clear();
  watched.clear();
  begun = started = rejected = false;
  serverVersion = 1;
  delete streamMeter;
  delete playMeter;
  delete telemetry;
  telemetry = new Telemetry(static_cast<Record*>(malloc(60 * sizeof(Record))), 60, static_cast<Event*>(malloc(20 * sizeof(Event))), 20);
  streamMeter = new StreamMeter(*telemetry);
  playMeter = new PlayMeter(*telemetry);
  gStats.~Stats();
  new (&gStats) Stats();
  delete ring;
  ring = nullptr;
  delete mp3;
  mp3 = nullptr;
  delete out;
  out = nullptr;
  serverSeen = lastRxMs = wsFailures = lastSeq = 0;
  haveSeq = streaming = false;
  flushReq = false;
  lastDataMs = 0;
}
inline bool happened(const std::string& event) {
  for (const std::string& e : events)
    if (e == event) return true;
  return false;
}
}  // namespace world

void device::begin() { world::begun = true; }
void device::start() { world::started = true; }
void device::watch(TaskHandle_t task) { world::watched.push_back(task); }
const Settings& device::settings() { return world::settings; }
StreamMeter& device::stream() { return *world::streamMeter; }
PlayMeter& device::play() { return *world::playMeter; }
uint64_t device::now() { return fake::ms(); }
int device::rssi() { return -58; }
uint32_t device::fillMs() { return gStats.ringUsed * 8 / 128; }
void device::event(const char* type, const char* text) { world::events.push_back(std::string(type) + ": " + text); }
bool device::rejected() { return world::rejected; }
bool device::serverChanged(uint32_t& seen, String& host, uint16_t& port) {
  if (seen == world::serverVersion) return false;
  seen = world::serverVersion;
  host = world::settings.host.c_str();
  port = world::settings.port;
  return true;
}
