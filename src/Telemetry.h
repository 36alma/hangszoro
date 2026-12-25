#pragma once
// A hangszóró mérései és eseményei. A hangot soha nem akaszthatja meg: a fogadó és a dekódoló taszk csak
// számlálót növel, vagy rövid eseményt tesz a sorba; a küldés külön, alacsony prioritású taszk dolga.
//
// Adat csak a szerver nyugtája után vész el: hálózat nélkül a mérések a PSRAM-ban gyűlnek (kb. 1 órányi).

#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <string>

constexpr uint32_t kNone = std::numeric_limits<uint32_t>::max();  // nem mérhető: a mező kimarad

// Egy 2 másodperces állapotjelentés.
struct Record {
  uint64_t uptimeMs = 0, bytes = 0;
  uint32_t no = 0, windowMs = 0, fillMs = 0, capacityMs = 0, underruns = 0, drops = 0;
  uint32_t fillMin = kNone, fillMax = kNone, underrunMs = 0, decodeErrors = 0, decodeUsMax = kNone, i2sUnderruns = 0;
  uint32_t connMs = 0, firstSeq = kNone, lastSeq = kNone, packets = 0, missed = 0, gapMax = kNone, gapAvg = kNone;
  uint32_t gaps100 = 0, gaps500 = 0, connects = 0, malformed = 0, wsFailures = 0;
  uint32_t channel = kNone, disconnects = 0, lastReason = kNone, gwRtt = kNone, gwLost = kNone;
  uint32_t heapFree = 0, heapMin = 0, heapLargest = 0, psramFree = 0, rttMs = kNone, stackFreeMin = kNone, backlog = 0;
  uint32_t cpu0 = kNone, cpu1 = kNone, otaPct = kNone, cfgRev = 0;
  float tempC = std::numeric_limits<float>::quiet_NaN();
  int8_t rssi = 1, rssiMin = 1;  // 1: nincs kapcsolat (a valódi érték negatív)
  bool playing = false, connected = false;
  char session[20] = "", bssid[18] = "";
};

struct Event {
  uint64_t uptimeMs;
  uint32_t no;
  uint16_t count;  // az egy másodpercen belüli azonosak egy eseménybe olvadnak
  char type[20];
  char data[150];  // a JSON-objektum belseje, kapcsos zárójel nélkül
};

class Telemetry {
 public:
  static constexpr size_t kMaxReports = 12, kMaxEvents = 20, kMaxBytes = 15000;

  Telemetry(Record* records, size_t recordCapacity, Event* events, size_t eventCapacity)
      : records_(records), recordCapacity_(recordCapacity), events_(events), eventCapacity_(eventCapacity) {}

  // Indításonként állandó adatok: chip, reset_reason, fw.
  void describe(const std::string& fw, const std::string& chip, const std::string& resetReason);

  void add(Record record);  // csak a küldő taszkból
  // Bármelyik taszkból. A `format` a JSON-objektum belseje: "\"gap_ms\":%u"
  void event(uint64_t now, const char* type, const char* format = "", ...);

  bool empty();
  uint32_t backlog() const { return (uint32_t)recordCount_; }
  // A következő köteg, a legrégebbi adattal elöl. `hello`: kész JSON, vagy üres.
  std::string batch(const std::string& bootId, uint64_t now, const std::string& hello);
  void settle();   // a legutóbbi köteg elintézve (átvették, vagy végleg hibás): eldobható
  void shrink();   // túl nagy volt: a következő legyen kisebb
  void failed() { failures_++; }

 private:
  std::string report(const Record& record) const;

  Record* records_;
  size_t recordCapacity_, recordStart_ = 0, recordCount_ = 0, sentRecords_ = 0;
  Event* events_;
  size_t eventCapacity_, eventStart_ = 0, eventCount_ = 0, sentEvents_ = 0;
  std::mutex eventMutex_;
  uint32_t recordNo_ = 0, eventNo_ = 0, failures_ = 0, reportsDropped_ = 0, eventsDropped_ = 0;
  size_t maxBytes_ = kMaxBytes;
  std::string fw_, chip_, resetReason_;
};

// Egy mérési ablak szélső értéke; az olvasás nullázza.
class Extreme {
 public:
  void up(uint32_t value) {
    uint32_t seen = value_.load(std::memory_order_relaxed);
    while ((seen == kNone || value > seen) && !value_.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
  }
  void down(uint32_t value) {
    uint32_t seen = value_.load(std::memory_order_relaxed);
    while (value < seen && !value_.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
  }
  uint32_t take() { return value_.exchange(kNone, std::memory_order_relaxed); }

 private:
  std::atomic<uint32_t> value_{kNone};
};

// A hang fogadása; a WebSocket-taszk hívja, a take() a küldő taszké.
class StreamMeter {
 public:
  explicit StreamMeter(Telemetry& telemetry) : telemetry_(telemetry) {}
  void connected(uint64_t now);
  void session(const char* id);  // a szerver STREAM_INFO üzenetéből
  void disconnected(uint64_t now, const char* reason);
  void packet(uint64_t now, uint32_t seq, size_t bytes, uint32_t fillMs, int rssi);
  void malformed() { malformed_++; }
  void take(uint64_t now, Record& record);

 private:
  Telemetry& telemetry_;
  std::atomic<bool> connected_{false};
  std::atomic<uint64_t> bytes_{0}, connectedAt_{0}, lastRx_{0};
  std::atomic<uint32_t> packets_{0}, missed_{0}, gaps100_{0}, gaps500_{0}, connects_{0}, malformed_{0}, failures_{0};
  std::atomic<uint32_t> firstSeq_{kNone}, lastSeq_{kNone}, gapSum_{0}, gapCount_{0};
  Extreme gapMax_;
  std::mutex sessionMutex_;
  char session_[20] = "";
};

// A lejátszás; a dekódoló taszk hívja, a take() a küldő taszké.
class PlayMeter {
 public:
  explicit PlayMeter(Telemetry& telemetry) : telemetry_(telemetry) {}
  void started(uint64_t now, int rssi);   // elindult vagy folytatódik a hang
  void starved(uint64_t now);             // lejátszás közben kifogyott a puffer
  void stopped(uint64_t now, int rssi);   // vége a hangnak, vagy megszakadt a kapcsolat
  void level(uint32_t fillMs) {
    fillMin_.down(fillMs);
    fillMax_.up(fillMs);
  }
  void decoded(uint32_t us) { decodeUs_.up(us); }
  void decodeError() { decodeErrors_++; }
  void seq(uint32_t last) { lastSeq_ = last; }
  void take(Record& record);

 private:
  void finish(uint64_t now, int rssi, const char* ended);

  Telemetry& telemetry_;
  uint64_t starvedAt_ = 0;
  std::atomic<bool> playing_{false};
  std::atomic<uint32_t> underruns_{0}, underrunMs_{0}, decodeErrors_{0}, lastSeq_{0};
  Extreme fillMin_, fillMax_, decodeUs_;
};
