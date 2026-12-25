#include "Telemetry.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include <ArduinoJson.h>

namespace {
constexpr uint32_t kMergeMs = 1000;   // ennyin belül az azonos típusú események összevonva mennek el
constexpr uint32_t kStallMs = 200;    // ennél hosszabb csomagszünet már esemény

void put(JsonObject group, const char* name, uint32_t value) {
  if (value != kNone) group[name] = value;
}
}  // namespace

void Telemetry::describe(const std::string& fw, const std::string& chip, const std::string& resetReason) {
  fw_ = fw;
  chip_ = chip;
  resetReason_ = resetReason;
}

void Telemetry::add(Record record) {
  record.no = ++recordNo_;
  if (recordCount_ == recordCapacity_) {  // tele: a legrégebbi esik ki
    recordStart_ = (recordStart_ + 1) % recordCapacity_;
    recordCount_--;
    reportsDropped_++;
    if (sentRecords_) sentRecords_--;
  }
  record.backlog = (uint32_t)recordCount_;
  records_[(recordStart_ + recordCount_++) % recordCapacity_] = record;
}

void Telemetry::event(uint64_t now, const char* type, const char* format, ...) {
  char data[sizeof(Event::data)];
  va_list args;
  va_start(args, format);
  int length = vsnprintf(data, sizeof data, format, args);
  va_end(args);
  if (length < 0 || length >= (int)sizeof data) data[0] = '\0';  // csonka JSON nem mehet ki

  std::lock_guard<std::mutex> lock(eventMutex_);
  for (size_t i = eventCount_; i > sentEvents_; i--) {
    Event& known = events_[(eventStart_ + i - 1) % eventCapacity_];
    if (strcmp(known.type, type) == 0) {
      if (now - known.uptimeMs >= kMergeMs || known.count == UINT16_MAX) break;
      known.count++;
      return;
    }
  }
  if (eventCount_ == eventCapacity_) {
    eventStart_ = (eventStart_ + 1) % eventCapacity_;
    eventCount_--;
    eventsDropped_++;
    if (sentEvents_) sentEvents_--;
  }
  Event& added = events_[(eventStart_ + eventCount_++) % eventCapacity_];
  added.uptimeMs = now;
  added.no = ++eventNo_;
  added.count = 1;
  snprintf(added.type, sizeof added.type, "%s", type);
  memcpy(added.data, data, sizeof data);
}

bool Telemetry::empty() {
  std::lock_guard<std::mutex> lock(eventMutex_);
  return recordCount_ == 0 && eventCount_ == 0;
}

std::string Telemetry::report(const Record& r) const {
  JsonDocument json;
  json["report_no"] = r.no;
  json["uptime_ms"] = r.uptimeMs;
  json["window_ms"] = r.windowMs;
  json["fill_ms"] = r.fillMs;
  json["capacity_ms"] = r.capacityMs;
  json["underruns"] = r.underruns;
  json["drops"] = r.drops;

  JsonObject play = json["play"].to<JsonObject>();
  play["playing"] = r.playing;
  put(play, "fill_min_ms", r.fillMin);
  put(play, "fill_max_ms", r.fillMax);
  put(play, "underrun_ms", r.underrunMs);
  put(play, "decode_errors", r.decodeErrors);
  put(play, "decode_us_max", r.decodeUsMax);
  put(play, "i2s_underruns", r.i2sUnderruns);

  JsonObject rx = json["rx"].to<JsonObject>();
  rx["connected"] = r.connected;
  if (r.connected) put(rx, "conn_ms", r.connMs);
  if (r.session[0]) rx["session"] = r.session;
  put(rx, "first_seq", r.firstSeq);
  put(rx, "last_seq", r.lastSeq);
  put(rx, "packets", r.packets);
  rx["bytes"] = r.bytes;
  put(rx, "missed", r.missed);
  put(rx, "gap_max_ms", r.gapMax);
  put(rx, "gap_avg_ms", r.gapAvg);
  put(rx, "gaps_100ms", r.gaps100);
  put(rx, "gaps_500ms", r.gaps500);
  put(rx, "connects", r.connects);
  put(rx, "malformed", r.malformed);
  put(rx, "ws_failures", r.wsFailures);

  JsonObject net = json["net"].to<JsonObject>();
  net["link"] = "wifi";
  if (r.rssi <= 0) net["rssi_dbm"] = r.rssi;
  if (r.rssiMin <= 0) net["rssi_min_dbm"] = r.rssiMin;
  put(net, "channel", r.channel);
  if (r.bssid[0]) net["bssid"] = r.bssid;
  put(net, "disconnects", r.disconnects);
  put(net, "last_disconnect_reason", r.lastReason);
  put(net, "gw_rtt_ms", r.gwRtt);
  put(net, "gw_lost", r.gwLost);

  JsonObject sys = json["sys"].to<JsonObject>();
  sys["fw"] = fw_;
  sys["chip"] = chip_;
  sys["reset_reason"] = resetReason_;
  put(sys, "heap_free", r.heapFree);
  put(sys, "heap_min", r.heapMin);
  put(sys, "heap_largest", r.heapLargest);
  put(sys, "psram_free", r.psramFree);
  if (!std::isnan(r.tempC)) sys["temp_c"] = std::round(r.tempC * 10) / 10;
  put(sys, "rtt_ms", r.rttMs);
  put(sys, "cpu0_pct", r.cpu0);
  put(sys, "cpu1_pct", r.cpu1);
  put(sys, "stack_free_min", r.stackFreeMin);
  put(sys, "backlog", r.backlog);
  put(sys, "ota_pct", r.otaPct);
  put(sys, "cfg_rev", r.cfgRev);
  sys["report_failures"] = failures_;
  sys["reports_dropped"] = reportsDropped_;
  sys["events_dropped"] = eventsDropped_;
  std::string out;
  serializeJson(json, out);
  return out;
}

std::string Telemetry::batch(const std::string& bootId, uint64_t now, const std::string& hello) {
  std::string out = "{\"v\":3,\"boot_id\":\"" + bootId + "\",\"uptime_ms\":" + std::to_string(now);
  if (!hello.empty()) out += ",\"hello\":" + hello;
  out += ",\"events\":[";
  {
    std::lock_guard<std::mutex> lock(eventMutex_);
    size_t half = maxBytes_ / 2;  // a mérésekből is férjen bele
    for (sentEvents_ = 0; sentEvents_ < eventCount_ && sentEvents_ < kMaxEvents && out.size() < half; sentEvents_++) {
      const Event& e = events_[(eventStart_ + sentEvents_) % eventCapacity_];
      if (sentEvents_) out += ',';
      out += "{\"no\":" + std::to_string(e.no) + ",\"type\":\"" + e.type +
             "\",\"uptime_ms\":" + std::to_string(e.uptimeMs) + ",\"data\":{" + e.data;
      if (e.count > 1) out += std::string(e.data[0] ? "," : "") + "\"count\":" + std::to_string(e.count);
      out += "}}";
    }
  }
  out += "],\"reports\":[";
  for (sentRecords_ = 0; sentRecords_ < recordCount_ && sentRecords_ < kMaxReports; sentRecords_++) {
    std::string next = report(records_[(recordStart_ + sentRecords_) % recordCapacity_]);
    if (sentRecords_ && out.size() + next.size() > maxBytes_) break;
    if (sentRecords_) out += ',';
    out += next;
  }
  return out + "]}";
}

void Telemetry::settle() {
  recordStart_ = (recordStart_ + sentRecords_) % recordCapacity_;
  recordCount_ -= sentRecords_;
  sentRecords_ = 0;
  std::lock_guard<std::mutex> lock(eventMutex_);
  eventStart_ = (eventStart_ + sentEvents_) % eventCapacity_;
  eventCount_ -= sentEvents_;
  sentEvents_ = 0;
}

void Telemetry::shrink() { maxBytes_ = maxBytes_ > 3000 ? maxBytes_ / 2 : maxBytes_; }

// ---------- fogadás ----------

void StreamMeter::connected(uint64_t now) {
  // a hézagot és a szünetet csak egy kapcsolaton belül számoljuk
  firstSeq_ = kNone;
  lastSeq_ = kNone;
  lastRx_ = 0;
  connectedAt_ = now;
  connects_++;
  connected_ = true;
  telemetry_.event(now, "ws_connected");
}

void StreamMeter::session(const char* id) {
  std::lock_guard<std::mutex> lock(sessionMutex_);
  snprintf(session_, sizeof session_, "%s", id);
}

void StreamMeter::disconnected(uint64_t now, const char* reason) {
  if (connected_.exchange(false)) {
    telemetry_.event(now, "ws_closed", "\"conn_ms\":%lu", (unsigned long)(now - connectedAt_));
    return;
  }
  failures_++;
  const char* http = strstr(reason, "HTTP ");  // a könyvtár így adja meg az elutasítás okát
  int status = http ? atoi(http + 5) : 0;
  if (status > 0)
    telemetry_.event(now, "ws_failed", "\"http_status\":%d", status);
  else
    telemetry_.event(now, "ws_failed");
}

void StreamMeter::packet(uint64_t now, uint32_t seq, size_t bytes, uint32_t fillMs, int rssi) {
  uint64_t before = lastRx_;
  if (before) {
    uint32_t gap = (uint32_t)(now - before);
    gapMax_.up(gap);
    gapSum_ += gap;
    gapCount_++;
    if (gap > 100) gaps100_++;
    if (gap > 500) gaps500_++;
    if (gap > kStallMs)
      telemetry_.event(now, "rx_stall", "\"gap_ms\":%lu,\"seq\":%lu,\"fill_ms\":%lu,\"rssi_dbm\":%d", (unsigned long)gap,
                       (unsigned long)seq, (unsigned long)fillMs, rssi);
  }
  uint32_t last = lastSeq_;
  if (last == kNone) {
    firstSeq_ = seq;
  } else {
    uint32_t missed = seq - (last + 1);
    if (missed != 0 && missed < 0x80000000u) {
      missed_ += missed;
      telemetry_.event(now, "seq_gap", "\"expected\":%lu,\"got\":%lu,\"missed\":%lu", (unsigned long)(last + 1),
                       (unsigned long)seq, (unsigned long)missed);
    }
  }
  lastSeq_ = seq;
  lastRx_ = now;
  packets_++;
  bytes_ += bytes;
}

void StreamMeter::take(uint64_t now, Record& r) {
  r.connected = connected_;
  r.connMs = r.connected ? (uint32_t)(now - connectedAt_) : 0;
  r.firstSeq = firstSeq_;
  r.lastSeq = lastSeq_;
  r.packets = packets_;
  r.bytes = bytes_;
  r.missed = missed_;
  uint32_t sum = gapSum_.exchange(0), count = gapCount_.exchange(0);
  r.gapAvg = count ? sum / count : kNone;
  r.gapMax = gapMax_.take();
  uint64_t last = lastRx_;
  // a most is tartó szünet is látszódjon, ne csak a vége után
  if (r.connected && last && now > last && (r.gapMax == kNone || now - last > r.gapMax)) r.gapMax = (uint32_t)(now - last);
  r.gaps100 = gaps100_;
  r.gaps500 = gaps500_;
  r.connects = connects_;
  r.malformed = malformed_;
  r.wsFailures = failures_;
  std::lock_guard<std::mutex> lock(sessionMutex_);
  memcpy(r.session, session_, sizeof session_);
}

// ---------- lejátszás ----------

void PlayMeter::finish(uint64_t now, int rssi, const char* ended) {
  if (!starvedAt_) return;
  uint32_t ms = (uint32_t)(now - starvedAt_);
  starvedAt_ = 0;
  underrunMs_ += ms;
  telemetry_.event(now, "underrun", "\"dur_ms\":%lu,\"seq\":%lu,\"rssi_dbm\":%d,\"ended\":\"%s\"", (unsigned long)ms,
                   (unsigned long)lastSeq_.load(), rssi, ended);
}

void PlayMeter::started(uint64_t now, int rssi) {
  finish(now, rssi, "resumed");
  playing_ = true;
}

void PlayMeter::starved(uint64_t now) {
  playing_ = false;
  if (starvedAt_) return;
  starvedAt_ = now;
  underruns_++;
}

void PlayMeter::stopped(uint64_t now, int rssi) {
  finish(now, rssi, "stopped");
  playing_ = false;
}

void PlayMeter::take(Record& r) {
  r.playing = playing_;
  r.underruns = underruns_;
  r.underrunMs = underrunMs_;
  r.decodeErrors = decodeErrors_;
  r.decodeUsMax = decodeUs_.take();
  r.fillMin = fillMin_.take();
  r.fillMax = fillMax_.take();
}
