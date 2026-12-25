#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebSocketsClient.h>
#include <WiFi.h>

#include <atomic>

#include "AudioGeneratorMP3.h"
#include "Device.h"
#include "Display.h"
#include "Log.h"
#include "Stats.h"
#include "StreamSource.h"

// Lánc: WebSocket (ws://<szerver>:8766/api/mixer/stream, Bearer token)
//       -> "CSGP" csomagok -> puffer -> MP3 dekóder -> PCM -> I2S -> PCM5102
//
// Belépés: a szerver a tokent ÉS a forrás IP-t ellenőrzi (az Eszközök fülön felvett IP).
// Interneten át (NAT mögül) a szerver a router PUBLIKUS IP-jét látja, azt kell felvenni.
//
// A Wi-Fi, a beállítás, a mérések küldése és a frissítés a Device.cpp dolga, külön taszkban.

constexpr size_t kRingBytes = 32 * 1024;
constexpr size_t kPrebufferBytes = 6 * 1024;  // ennyi adat kell a (újra)induláshoz
constexpr size_t kHeaderBytes = 15;           // "CSGP"(4) seq(4) ts(4) status(1) len(2)
constexpr uint32_t kRxTimeoutMs = 5000;       // a mixer csend alatt is küld; hallgatás = hiba
constexpr uint32_t kIdleDrainMs = 1500;       // ennyi adatmentes idő után a prebuffer alatti maradékot ürítjük
constexpr uint8_t kStatusIdle = 0;            // MixerStatus.IDLE a csomagfejlécben
constexpr float kGain = 0.5f;
constexpr uint32_t kReconnectMs = 2000;
constexpr uint32_t kRejectedMs = 30000;       // elutasítás után ritkábban próbálkozunk
constexpr int kNeedMoreData = 0x0001;         // MAD_ERROR_BUFLEN: a normál utántöltés jele, nem hiba
constexpr uint32_t kFrameSamples = 1152;

WebSocketsClient ws;
StreamSource* ring = nullptr;
AudioGeneratorMP3* mp3 = nullptr;
TapOutput* out = nullptr;
String authHeader;
String serverHost;
uint16_t serverPort = 0;
uint32_t serverSeen = 0;
// WebSocket task (0-s mag) tulajdona:
uint32_t lastRxMs = 0;
uint32_t wsFailures = 0;
uint32_t lastSeq = 0;
bool haveSeq = false;
// Dekóder task (1-es mag) tulajdona:
bool streaming = false;  // a dekóder fut
// A WS task kéri, a dekóder task végrehajtja (dekóder leállítás + puffer ürítés).
std::atomic<bool> flushReq{false};
std::atomic<uint32_t> lastDataMs{0};  // az utolsó pufferbe írt MP3 adat ideje (ws task írja)

void requestFlush() { flushReq = true; }
void wsTask(void*);
void decoderTask(void*);

void stopDecoder() {
  if (mp3 && mp3->isRunning()) mp3->stop();
  streaming = false;
}

// Csomag: 15 bájtos big-endian fejléc + MP3 payload. Hibás csomagot eldobunk.
void onBinary(const uint8_t* d, size_t len) {
  size_t declared = len >= kHeaderBytes ? (((size_t)d[13] << 8) | d[14]) : 0;
  if (len < kHeaderBytes || memcmp(d, "CSGP", 4) != 0 || len - kHeaderBytes != declared) {
    gStats.malformed++;
    device::stream().malformed();
    return;
  }
  uint32_t seq = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 8) | d[7];
  if (haveSeq) {
    uint32_t gap = seq - (lastSeq + 1u);
    if (gap < 0x80000000u) { gStats.lost += gap; lastSeq = seq; }
  } else {
    haveSeq = true;
    lastSeq = seq;
  }
  device::stream().packet(device::now(), seq, len, device::fillMs(), device::rssi());
  device::play().seq(seq);
  gStats.mixStatus = d[12];
  static uint8_t lastStatus = 0xFF;
  if (d[12] != lastStatus) {
    static const char* const kNames[] = {"IDLE", "MUSIC", "MIC", "MUSIC+MIC", "BELL"};
    LOGF("[mix] status: %s -> %s\n", lastStatus < 5 ? kNames[lastStatus] : "-",
         d[12] < 5 ? kNames[d[12]] : "?");
    lastStatus = d[12];
  }
  // IDLE (semmi nem szól): a csend-csomagokat eldobjuk, és az IDLE-be váltáskor egyszer
  // leállítjuk a dekódert + ürítjük a puffert. Nem-IDLE csomagnál a prebuffer után újraindul.
  static bool wasIdle = false;
  bool idle = d[12] == kStatusIdle;
  if (idle) {
    if (!wasIdle) requestFlush();
    wasIdle = true;
    return;
  }
  wasIdle = false;
  if (declared == 0 || flushReq) return;  // ürítés közben nem írunk a pufferbe
  size_t w = ring->write(d + kHeaderBytes, declared);
  if (w > 0) lastDataMs = millis();
  if (w < declared) {  // túlcsordulás: szinkronvesztés, újrakezdjük
    gStats.dropped++;
    device::event("overflow", "a puffer megtelt");
    LOGLN("[ws] buffer overflow, flushing");
    requestFlush();
  }
}

void onWsEvent(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      LOGLN("[ws] connected");
      wsFailures = 0;
      gStats.wsFailures = 0;
      gStats.wsConnected = true;
      device::stream().connected(device::now());
      ws.setReconnectInterval(kReconnectMs);
      haveSeq = false;
      lastRxMs = millis();
      requestFlush();
      break;
    case WStype_DISCONNECTED: {
      wsFailures++;
      gStats.wsFailures = wsFailures;
      gStats.wsConnected = false;
      requestFlush();
      // Kézfogás-hiba esetén a könyvtár az okot a payloadban adja (pl. "... HTTP 403").
      char reason[96] = "";
      if (payload && length > 0) {
        size_t n = length < sizeof(reason) - 1 ? length : sizeof(reason) - 1;
        memcpy(reason, payload, n);
        reason[n] = '\0';
      }
      device::stream().disconnected(device::now(), reason);
      ws.setReconnectInterval(device::rejected() ? kRejectedMs : kReconnectMs);
      LOGF("[ws] disconnected (attempt %u) %s\n", (unsigned)wsFailures, reason);
      if (strstr(reason, "403"))
        LOGLN("[ws] rejected: bad/expired token, or this device's public IP is not the registered one");
      break;
    }
    case WStype_TEXT: {  // STREAM_INFO: a bitrátát a kijelző mutatja
      lastRxMs = millis();
      gStats.lastRxMs = lastRxMs;
      JsonDocument si;
      if (!deserializeJson(si, (const char*)payload) && si["bitrate_kbps"].is<uint32_t>())
        gStats.bitrateKbps = si["bitrate_kbps"].as<uint32_t>();
      if (si["session"].is<const char*>()) device::stream().session(si["session"].as<const char*>());
      LOGF("[ws] %s\n", (const char*)payload);
      break;
    }
    case WStype_BIN:
      lastRxMs = millis();
      gStats.lastRxMs = lastRxMs;
      onBinary(payload, length);
      break;
    default:
      break;
  }
}

void startWs() {
  const Settings& cfg = device::settings();
  if (!cfg.token.empty()) {
    authHeader = String("Authorization: Bearer ") + cfg.token.c_str();
    ws.setExtraHeaders(authHeader.c_str());
  }
  ws.onEvent(onWsEvent);
  ws.setReconnectInterval(kReconnectMs);
  ws.begin(serverHost.c_str(), serverPort, cfg.path.c_str());
  LOGF("[ws] connecting to %s:%u%s\n", serverHost.c_str(), serverPort, cfg.path.c_str());
}

void setup() {
  LOG_BEGIN(115200);
  delay(300);
  LOGLN("[boot] hangszoro");

  device::begin();
  const Settings& cfg = device::settings();

  ring = new StreamSource(kRingBytes);
  if (!ring->ok()) {
    LOGLN("[mem] ring buffer alloc failed");
    device::event("error", "nincs memória a hangpuffernek");
    device::start();  // hang nélkül is jelentsen, és frissíthető maradjon
    return;
  }
  out = new TapOutput();
  int bck = cfg.bck, lrck = cfg.lrck, din = cfg.din;
#if CONFIG_IDF_TARGET_ESP32C3
  // A többi tű itt a flash és az USB vonala: egy S3-ra írt config.json az első hangnál összeomlást okozna.
  auto usable = [](int pin) { return (pin >= 0 && pin <= 10) || pin == 20 || pin == 21; };
  if (!usable(bck) || !usable(lrck) || !usable(din)) {
    device::event("error", "hibás i2s tűk, az alapértékek élnek");
    const Settings fallback = Settings::defaults();
    bck = fallback.bck, lrck = fallback.lrck, din = fallback.din;
  }
#endif
  out->SetPinout(bck, lrck, din);
  out->SetLsbJustified(cfg.lsb != 0);  // left-justified: nincs 1 bites eltolás a LRCK élhez képest (Philips I2S helyett)
  out->SetGain(kGain);
  mp3 = new AudioGeneratorMP3();
  mp3->RegisterStatusCB([](void*, int code, const char*) {
    if (code != kNeedMoreData) device::play().decodeError();
  }, nullptr);
  gStats.ringCap = kRingBytes;
  displayBegin(cfg.sda, cfg.scl, cfg.name.c_str(), cfg.ip.c_str());

  device::start();  // Wi-Fi és mérések; a WebSocket a wsTaskban indul, amint van hálózat

  // Dekóder: 1-es mag, magasabb prioritás, hogy a hálózat ne akassza meg az I2S-t.
  // WebSocket + WiFi állapot: 0-s mag (a WiFi stack is ott fut).
  // Az egymagos C3-on nincs 1-es mag: ott az xTaskCreateUniversal mag nélkül indít, és a prioritás dönt.
  TaskHandle_t decoder = nullptr, socket = nullptr;
  if (xTaskCreateUniversal(decoderTask, "decoder", 10240, nullptr, 3, &decoder, 1) != pdPASS ||
      xTaskCreatePinnedToCore(wsTask, "ws", 8192, nullptr, 2, &socket, 0) != pdPASS) {
    LOGLN("[boot] task start failed");
    device::event("error", "nem indult el egy taszk");
  }
  if (decoder) device::watch(decoder);
  if (socket) device::watch(socket);
}

// WebSocket task: hálózat, csomagok -> StreamBuffer.
void wsTask(void*) {
  for (;;) {
    // WiFi nélkül nincs értelme a WebSocketnek; az újracsatlakozást a setAutoReconnect végzi
    // (a kézi WiFi.reconnect() ütközik vele: "sta is connecting, return error").
    if (WiFi.status() != WL_CONNECTED) {
      static uint32_t lastLog = 0;
      if (millis() - lastLog > 5000) {
        lastLog = millis();
        LOGF("[net] no WiFi (status=%d), check the 'wifi' settings (2.4 GHz only)\n", (int)WiFi.status());
      }
      requestFlush();
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    // Első indulás, vagy a szerver máshol van, mint eddig.
    if (device::serverChanged(serverSeen, serverHost, serverPort)) {
      if (ws.isConnected()) ws.disconnect();
      startWs();
    }
    ws.loop();

    // Néma kapcsolat: újracsatlakozás.
    if (ws.isConnected() && millis() - lastRxMs > kRxTimeoutMs) {
      LOGLN("[ws] no data for 5 s, reconnecting");
      lastRxMs = millis();
      ws.disconnect();
    }
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}

// Dekóder task: StreamBuffer -> MP3 -> PCM -> I2S. A dekóder és a puffer ürítése itt él.
void decoderTask(void*) {
  for (;;) {
    gStats.ringUsed = ring->available();

    if (flushReq) {
      stopDecoder();
      device::play().stopped(device::now(), device::rssi());
      ring->clear();
      flushReq = false;
      continue;
    }

    if (streaming) {
      uint32_t samples = out->samples;
      int64_t started = esp_timer_get_time();
      bool running = mp3->isRunning() && mp3->loop();
      samples = out->samples - samples;
      // egy keretre jutó idő; a loop() egyszerre többet is dekódolhat
      if (samples)
        device::play().decoded((esp_timer_get_time() - started) * kFrameSamples / max(samples, kFrameSamples));
      device::play().level(device::fillMs());
      if (running) {
        vTaskDelay(1);  // a DMA 65 ms-ot tárol: ennyi pihenő belefér, és így mérhető a mag terheltsége
      } else {          // elfogyott az adat: újra előpufferelünk
        LOGLN("[mp3] underrun, rebuffering");
        device::play().starved(device::now());
        stopDecoder();
      }
    } else if (ring->available() >= kPrebufferBytes) {
      streaming = mp3->begin(ring, out);
      if (streaming) {
        device::play().started(device::now(), device::rssi());
      } else {
        LOGLN("[mp3] begin failed");
        device::event("error", "a dekóder nem indult el");
        vTaskDelay(pdMS_TO_TICKS(100));
      }
    } else {
      // A stream elhallgatott, de a puffer a prebuffer alatt ragadt (~18%): nem indul el,
      // nem is ürül magától. Elavult maradék, eldobjuk, hogy újracsatlakozáskor tiszta legyen.
      if (ring->available() > 0 && millis() - lastDataMs > kIdleDrainMs) {
        LOGLN("[buf] idle, draining leftover");
        ring->clear();
      }
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
}

void loop() { vTaskDelay(pdMS_TO_TICKS(1000)); }  // minden munka a task-okban fut
