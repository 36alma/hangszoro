#include "Device.h"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <NetworkUdp.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <ping/ping_sock.h>

#include <memory>

#include "Agent.h"
#include "Console.h"
#include "Log.h"
#include "Ota.h"
#include "Stats.h"

namespace {
constexpr uint32_t kSampleMs = 200, kRecordMs = 2000;
constexpr uint32_t kJoinMs = 20000;            // ennyi idő után próbáljuk a másik Wi-Fit
constexpr uint32_t kHttpMs = 2000;
constexpr uint16_t kHelpPort = 8767;
constexpr size_t kRecords = 1800, kRecordsWithoutPsram = 60;  // 1 óra, illetve 2 perc
constexpr size_t kEvents = 100, kEventsWithoutPsram = 20;
constexpr uint32_t kLowHeap = 20 * 1024;

// ---------- a két tárhely ----------

class NvsStorage : public Storage {
 public:
  void open() { ready_ = prefs_.begin("hangszoro", false); }
  bool read(const char* name, std::string& value) override {
    size_t size = ready_ && prefs_.isKey(name) ? prefs_.getBytesLength(name) : 0;
    if (!size) return false;
    value.resize(size);
    return prefs_.getBytes(name, &value[0], size) == size;
  }
  bool write(const char* name, const std::string& value) override {
    return ready_ && prefs_.putBytes(name, value.data(), value.size()) == value.size();
  }
  void erase(const char* name) override {
    if (ready_ && prefs_.isKey(name)) prefs_.remove(name);
  }

 private:
  Preferences prefs_;
  bool ready_ = false;
};

class FileStorage : public Storage {
 public:
  void open(bool repair) { ready_ = LittleFS.begin(repair); }
  bool read(const char* name, std::string& value) override {
    if (!ready_ || !LittleFS.exists(path(name))) return false;
    File file = LittleFS.open(path(name), "r");
    if (!file || file.isDirectory()) return false;
    value.resize(file.size());
    return file.read(reinterpret_cast<uint8_t*>(&value[0]), value.size()) == value.size();
  }
  bool write(const char* name, const std::string& value) override {
    if (!ready_) return false;
    const char* const kPartial = "/uj.tmp";
    File file = LittleFS.open(kPartial, "w");
    if (!file) return false;
    bool complete = file.write(reinterpret_cast<const uint8_t*>(value.data()), value.size()) == value.size();
    file.close();
    return complete && LittleFS.rename(kPartial, path(name));  // az átnevezés egy lépés: vagy a régi, vagy az új él
  }
  void erase(const char* name) override {
    if (ready_ && LittleFS.exists(path(name))) LittleFS.remove(path(name));
  }

 private:
  static String path(const char* name) { return String("/") + name; }
  bool ready_ = false;
};

NvsStorage gNvs;
FileStorage gFiles;
DeviceConfig gConfig(gNvs, gFiles);
Settings gSettings;
Identity gMe;
ota::State gOta = ota::State::kIdle;
bool gCryptoOk = false;

std::unique_ptr<Telemetry> gTelemetry;
std::unique_ptr<StreamMeter> gStream;
std::unique_ptr<PlayMeter> gPlay;
std::unique_ptr<Agent> gAgent;

// ---------- mérések ----------

std::atomic<int> gRssi{1};
int gRssiMin = 1;
std::atomic<bool> gOnline{false};
std::atomic<uint32_t> gDisconnects{0}, gLastReason{kNone}, gPingLost{0};
std::atomic<uint64_t> gOfflineSince{0};
Extreme gPing;
esp_ping_handle_t gPingSession = nullptr;
std::atomic<TaskHandle_t> gWatched[4] = {};
uint32_t gRtt = kNone, gOtaPct = kNone;
uint64_t gLastRecord = 0, gLastSample = 0, gJoinedAt = 0;
bool gSecondWifi = false;
NetworkClient gClient;
HTTPClient gHttp;
NetworkUDP gUdp;
bool gUdpOpen = false;
std::string gLine;

std::mutex gServerMutex;
String gServerHost;
uint16_t gServerPort = 0;
std::atomic<uint32_t> gServerVersion{0};
std::atomic<bool> gRejected{false};

const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_EXT: return "external";
    default: return "unknown";
  }
}

// Egy mag terheltsége az előző hívás óta, az üresjárati taszk futásidejéből.
uint32_t cpuPercent(int core, uint32_t elapsedUs) {
  if (core >= portNUM_PROCESSORS) return kNone;  // az ESP32-C3-nak csak egy magja van
  static uint32_t before[2] = {0, 0};
  uint32_t idle = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(core), spent = idle - before[core];
  before[core] = idle;
  return elapsedUs ? 100 - std::min<uint32_t>(100, (uint64_t)spent * 100 / elapsedUs) : kNone;
}

void sample(uint64_t now) {
  gLastSample = now;
  int rssi = gOnline ? WiFi.RSSI() : 1;
  if (rssi >= 0) rssi = 1;
  gRssi = rssi;
  if (rssi < gRssiMin || gRssiMin > 0) gRssiMin = rssi;
}

void record(uint64_t now) {
  static int64_t before = 0;
  static bool lowHeap = false;
  int64_t us = esp_timer_get_time();
  Record r;
  r.uptimeMs = now;
  r.windowMs = (uint32_t)(now - gLastRecord);
  gLastRecord = now;
  r.fillMs = device::fillMs();
  uint32_t kbps = gStats.bitrateKbps ? gStats.bitrateKbps.load() : 128;
  r.capacityMs = gStats.ringCap * 8 / kbps;
  r.drops = gStats.dropped;
  gStream->take(now, r);
  gPlay->take(r);
  r.i2sUnderruns = TapOutput::underruns();
  r.rssi = (int8_t)gRssi.load();
  r.rssiMin = (int8_t)gRssiMin;
  gRssiMin = 1;
  if (gOnline) {
    r.channel = WiFi.channel();
    snprintf(r.bssid, sizeof r.bssid, "%s", WiFi.BSSIDstr().c_str());
  }
  r.disconnects = gDisconnects;
  r.lastReason = gLastReason;
  r.gwRtt = gPing.take();
  r.gwLost = gPingLost;
  r.heapFree = esp_get_free_internal_heap_size();
  r.heapMin = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
  r.heapLargest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  r.psramFree = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  r.tempC = temperatureRead();
  r.rttMs = gRtt;
  r.cpu0 = cpuPercent(0, (uint32_t)(us - before));
  r.cpu1 = cpuPercent(1, (uint32_t)(us - before));
  before = us;
  for (auto& watched : gWatched)
    if (TaskHandle_t task = watched) r.stackFreeMin = std::min<uint32_t>(r.stackFreeMin, uxTaskGetStackHighWaterMark(task));
  r.cfgRev = gConfig.active().rev;
  r.otaPct = gOtaPct;
  if (r.heapFree < kLowHeap && !lowHeap)
    gTelemetry->event(now, "low_heap", "\"heap_free\":%lu,\"heap_largest\":%lu", (unsigned long)r.heapFree,
                      (unsigned long)r.heapLargest);
  lowHeap = r.heapFree < kLowHeap;
  gTelemetry->add(r);
}

// ---------- hálózat ----------

void stopPing() {
  if (!gPingSession) return;
  esp_ping_stop(gPingSession);
  esp_ping_delete_session(gPingSession);
  gPingSession = nullptr;
}

void startPing() {
  stopPing();
  esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
  config.count = ESP_PING_COUNT_INFINITE;
  config.task_prio = 1;
  IPAddress gateway = WiFi.gatewayIP();
  if (!gateway) return;
  ipaddr_aton(gateway.toString().c_str(), &config.target_addr);
  esp_ping_callbacks_t callbacks = {};
  callbacks.on_ping_success = [](esp_ping_handle_t session, void*) {
    uint32_t ms = 0;
    esp_ping_get_profile(session, ESP_PING_PROF_TIMEGAP, &ms, sizeof ms);
    gPing.up(ms);
  };
  callbacks.on_ping_timeout = [](esp_ping_handle_t, void*) { gPingLost++; };
  if (esp_ping_new_session(&config, &callbacks, &gPingSession) == ESP_OK) esp_ping_start(gPingSession);
}

// A Wi-Fi saját taszkja hívja: csak jegyez, dolgozni a küldő taszk fog.
void onWifi(arduino_event_id_t id, arduino_event_info_t info) {
  uint64_t now = device::now();
  if (id == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    uint8_t reason = info.wifi_sta_disconnected.reason;
    gLastReason = reason;
    if (!gOnline.exchange(false)) return;  // sikertelen próbálkozás, nem szakadás
    gOfflineSince = now;
    gDisconnects++;
    gTelemetry->event(now, "net_down", "\"reason\":%u,\"reason_name\":\"%s\",\"rssi_dbm\":%d", reason,
                      WiFi.disconnectReasonName((wifi_err_reason_t)reason), std::min(gRssi.load(), 0));
  } else if (id == ARDUINO_EVENT_WIFI_STA_GOT_IP && !gOnline.exchange(true)) {
    gTelemetry->event(now, "net_up", "\"took_ms\":%lu,\"rssi_dbm\":%d,\"channel\":%d,\"bssid\":\"%s\"",
                      (unsigned long)(now - gOfflineSince), (int)WiFi.RSSI(), (int)WiFi.channel(), WiFi.BSSIDstr().c_str());
  }
}

void join(uint64_t now) {
  const Settings& s = gConfig.active();
  bool second = gSecondWifi && !s.ssid2.empty();
  gJoinedAt = now;
  WiFi.begin((second ? s.ssid2 : s.ssid).c_str(), (second ? s.pass2 : s.pass).c_str());
  LOGF("[net] connecting to '%s'\n", (second ? s.ssid2 : s.ssid).c_str());
}

void startWifi() {
  const Settings& s = gConfig.active();
  if (!s.usable()) {
    LOGLN("[net] no Wi-Fi settings, use the 'wifi' command");
    return;
  }
  WiFi.persistent(false);  // a jelszó csak a saját két másolatunkban van
  WiFi.onEvent(onWifi);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(s.hostname.c_str());
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);  // az energiatakarékos mód több száz ms-os késéseket okozna
  IPAddress ip, mask, gateway, dns;
  if (!s.ip.empty()) {
    if (ip.fromString(s.ip.c_str()) && mask.fromString(s.mask.c_str())) {
      gateway.fromString(s.gateway.c_str());
      dns.fromString(s.dns.c_str());
      WiFi.config(ip, gateway, mask, dns);
    } else {
      LOGLN("[net] invalid static IP settings, using DHCP");
    }
  }
  join(device::now());
#ifdef CFG_WIFI_TX_POWER
  WiFi.setTxPower(CFG_WIFI_TX_POWER);  // a join() után: addigra biztosan fut a Wi-Fi
#endif
}

void linkTick(uint64_t now) {
  static bool wasOnline = false;
  bool online = gOnline;
  if (online != wasOnline) {
    wasOnline = online;
    LOGF("[net] %s %s\n", online ? "connected, ip" : "link lost", WiFi.localIP().toString().c_str());
    online ? startPing() : stopPing();
    if (!online) {
      gJoinedAt = now;
      gUdp.stop();
      gUdpOpen = false;
    }
  }
  if (online || !gConfig.active().usable() || now - gJoinedAt < kJoinMs) return;
  // a beépített újracsatlakozás nem segített: a tartalék hálózat jön, vagy tiszta lappal ugyanaz
  gSecondWifi = !gSecondWifi && !gConfig.active().ssid2.empty();
  // A bontásra a beépített újracsatlakozás is elindulna a régi hálózattal, és a mi begin() hívásunk hibára futna.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  delay(100);  // a bontás eseménye eddigre lefut
  join(now);
  WiFi.setAutoReconnect(true);
}

void publishServer() {
  const Settings& s = gConfig.active();
  std::lock_guard<std::mutex> lock(gServerMutex);
  if (gServerVersion && gServerHost == s.host.c_str() && gServerPort == s.port) return;
  gServerHost = s.host.c_str();
  gServerPort = s.port;
  gServerVersion++;
}

[[noreturn]] void restart(const char* why) {
  LOGF("[device] restart: %s\n", why);
  delay(200);
  esp_restart();
}

void post(uint64_t now) {
#ifdef HANGSZORO_BROKEN  // env:hibas: szándékosan nem éri el a szervert, így próbálható ki a visszaállás
  return;
#endif
  const Settings& s = gConfig.active();
  std::string body = gAgent->body(now), reply;
  gHttp.setReuse(true);
  gHttp.setConnectTimeout(kHttpMs);
  gHttp.setTimeout(kHttpMs);
  int status = 0;
  int64_t started = esp_timer_get_time();
  if (gHttp.begin(gClient, s.host.c_str(), s.port, "/api/device/telemetry")) {
    gHttp.addHeader("Content-Type", "application/json");
    gHttp.addHeader("Authorization", ("Bearer " + s.token).c_str());
    status = gHttp.POST(reinterpret_cast<uint8_t*>(&body[0]), body.size());
    if (status > 0) reply = gHttp.getString().c_str();
    gHttp.end();
  }
  gRtt = status > 0 ? (uint32_t)((esp_timer_get_time() - started) / 1000) : kNone;
  static int lastStatus = 200;
  if (status != lastStatus) LOGF("[device] telemetry status %d\n", status);
  lastStatus = status;
  if (gAgent->answered(device::now(), std::max(status, 0), reply)) restart("new settings on trial");
  gRejected = gAgent->rejected();
  publishServer();
}

void askForHelp(uint64_t now) {
  if (!gUdpOpen) gUdpOpen = gUdp.begin(kHelpPort);
  std::string datagram = gAgent->help(now);
  auto send = [&](IPAddress target) {
    if (!gUdp.beginPacket(target, kHelpPort)) return;
    gUdp.write(reinterpret_cast<const uint8_t*>(datagram.data()), datagram.size());
    gUdp.endPacket();
  };
  send(WiFi.broadcastIP());
  IPAddress known;  // másik alhálózatba az üzenetszórás nem jut el, az ismert cím igen
  if (known.fromString(gConfig.active().host.c_str())) send(known);
  LOGLN("[device] asking for help");
}

void listenForHelp(uint64_t now) {
  if (!gUdpOpen) return;
  for (int size = gUdp.parsePacket(); size > 0; size = gUdp.parsePacket()) {
    std::string datagram(size, '\0');
    datagram.resize(std::max(0, (int)gUdp.read(reinterpret_cast<uint8_t*>(&datagram[0]), size)));
    if (gAgent->heard(now, datagram)) restart("settings received, on trial");
    publishServer();
  }
}

// ---------- frissítés ----------

void update(const Offer& offer) {
  gTelemetry->event(device::now(), "ota_start", "\"version\":\"%s\"", offer.version.c_str());
  std::string error;
  bool installed = ota::install(gNvs, offer, gConfig.active(), [](int percent) {
    uint64_t now = device::now();
    gOtaPct = percent;
    if (now - gLastSample >= kSampleMs) sample(now);
    if (now - gLastRecord >= kRecordMs) {
      record(now);
      if (gAgent->postDue(now)) post(now);
    }
    // a flash írása közben a hang akadna; megszakadt streamnél az utolsó állapot már nem számít
    return !gStats.wsConnected || gStats.mixStatus == 0;
  }, error);
  gOtaPct = installed ? 100 : kNone;
  if (!installed)
    gTelemetry->event(device::now(), "ota_failed", "\"version\":\"%s\",\"error\":\"%s\"", offer.version.c_str(),
                      error.c_str());
  record(device::now());
  post(device::now());  // a szerver tudja meg, mielőtt eltűnünk
  if (installed) restart("new firmware");
}

void proofTick(uint64_t now) {
  if (gOta == ota::State::kIdle) return;
  if (gAgent->confirmed()) {
    if (gOta == ota::State::kUnproven) {
      gTelemetry->event(now, "ota_done", "\"version\":\"%s\"", ota::target().c_str());
      ota::prove(gNvs);
      gConfig.release();
      gAgent->hold(false);
    } else {
      ota::forget(gNvs);
    }
    gOta = ota::State::kIdle;
  } else if (gOta == ota::State::kUnproven && now > ota::kProofMs) {
    ota::rollBack();
  }
}

// ---------- USB-s parancsok ----------

void consoleTick() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\b' || c == 127) {
      if (!gLine.empty()) gLine.pop_back();
      continue;
    }
    if (c != '\n' && c != '\r') {
      if (gLine.size() < 200) gLine += c;
      continue;
    }
    if (gLine.empty()) continue;
    bool again = false;
    String status = String("Firmware: ") + ota::version() + ", Wi-Fi: " +
                    (gOnline ? "kapcsolódva, " + WiFi.localIP().toString() + ", " + String(gRssi.load()) + " dBm" : String("nincs kapcsolat")) +
                    "\nSzerver: " + (gAgent->confirmed() ? "eléri" : gRejected ? "elutasítja" : "még nem érte el") +
                    (gCryptoOk ? "" : "\nHIBA: a titkosítás önellenőrzése nem sikerült");
    std::string answer = console::run(gLine, gConfig, gMe, status.c_str(), again);
    if (gLine == "torol nvs" || gLine == "torol fajl") {  // próbához: a másik másolatból kell helyreállnia
      (gLine == "torol nvs" ? static_cast<Storage&>(gNvs) : static_cast<Storage&>(gFiles)).erase("beallitas");
      answer = "Törölve. Újraindulok.";
      again = true;
    }
    gLine.clear();
    Serial.println(answer.c_str());
    Serial.flush();
    if (again) restart("console");
  }
}

void task(void*) {
  for (;;) {
    uint64_t now = device::now();
    consoleTick();
    linkTick(now);
    if (now - gLastSample >= kSampleMs) sample(now);
    if (now - gLastRecord >= kRecordMs) record(now);
    if (gOnline) {
      if (gAgent->postDue(now)) post(now);
      if (gAgent->helpDue(now)) askForHelp(now);
      listenForHelp(now);
      Offer offer = gAgent->takeOffer();
      if (offer.valid()) update(offer);
    }
    if (gAgent->trialOver(now)) restart("trial failed, previous settings restored");
    publishServer();
    proofTick(now);
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
}  // namespace

void device::begin() {
#if !HANGSZORO_SERIAL_LOG
  Serial.begin(115200);  // a naplózás prodban kimarad, a parancsok nem
#endif
  gNvs.open();
  gOta = ota::begin(gNvs);
  bool unproven = gOta == ota::State::kUnproven;
  gFiles.open(!unproven);
  gConfig.begin(unproven);
  gSettings = gConfig.active();
  gCryptoOk = provision::selfTest();

  uint8_t mac[6];
  char text[18];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(text, sizeof text, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  gMe.mac = text;
  gMe.uuid = provision::uuidFor(gMe.mac);
  if (gCryptoOk) gMe.key = provision::unhex(gSettings.key);

  bool psram = psramFound();
  size_t records = psram ? kRecords : kRecordsWithoutPsram, events = psram ? kEvents : kEventsWithoutPsram;
  auto reserve = [psram](size_t bytes) { return psram ? ps_malloc(bytes) : malloc(bytes); };
  gTelemetry.reset(new Telemetry(static_cast<Record*>(reserve(records * sizeof(Record))), records,
                                 static_cast<Event*>(reserve(events * sizeof(Event))), events));
  gTelemetry->describe(ota::version(), ESP.getChipModel(), resetReason());
  gStream.reset(new StreamMeter(*gTelemetry));
  gPlay.reset(new PlayMeter(*gTelemetry));
  char bootId[9];
  snprintf(bootId, sizeof bootId, "%08lx", (unsigned long)esp_random());
  gAgent.reset(new Agent(gConfig, *gTelemetry, gMe, ota::version(), bootId));
  gAgent->hold(unproven);
  gTelemetry->event(now(), "boot", "\"reset_reason\":\"%s\",\"fw\":\"%s\",\"config\":\"%s\"", resetReason(), ota::version(),
                    gConfig.source().c_str());
  if (gOta == ota::State::kReverted)
    gTelemetry->event(now(), "ota_reverted", "\"version\":\"%s\"", ota::target().c_str());
  publishServer();
}

const Settings& device::settings() { return gSettings; }

void device::start() {
  startWifi();
  TaskHandle_t handle = nullptr;
  if (xTaskCreatePinnedToCore(task, "device", 12288, nullptr, 1, &handle, 0) == pdPASS) watch(handle);
}

void device::watch(TaskHandle_t handle) {
  for (auto& watched : gWatched) {
    TaskHandle_t empty = nullptr;
    if (watched.compare_exchange_strong(empty, handle)) return;
  }
}

StreamMeter& device::stream() { return *gStream; }
PlayMeter& device::play() { return *gPlay; }
uint64_t device::now() { return (uint64_t)esp_timer_get_time() / 1000; }
int device::rssi() { return std::min(gRssi.load(), 0); }

uint32_t device::fillMs() {
  uint32_t kbps = gStats.bitrateKbps ? gStats.bitrateKbps.load() : 128;
  return gStats.ringUsed * 8 / kbps;
}

void device::event(const char* type, const char* text) { gTelemetry->event(now(), type, "\"text\":\"%s\"", text); }

bool device::serverChanged(uint32_t& seen, String& host, uint16_t& port) {
  if (seen == gServerVersion) return false;
  std::lock_guard<std::mutex> lock(gServerMutex);
  seen = gServerVersion;
  host = gServerHost;
  port = gServerPort;
  return true;
}

bool device::rejected() { return gRejected; }
