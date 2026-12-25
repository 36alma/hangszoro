#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>

#include "AudioOutputI2S.h"
#include "Log.h"
#include "config_defaults.h"

// DAC teszt (env:dactest): folyamatos szinuszhullám az I2S-en, WiFi, WebSocket, dekóder és OLED nélkül.
// Ha itt is zúg a DAC, a hiba a bekötésben, a tápban vagy a modulban van, nem a streamben.
// A tűk a data/config.json i2s szekciójából jönnek (mint a valódi firmware-ben), anélkül az alapértékek.

constexpr int kRateHz = 44100;
constexpr int kPeriodSamples = 100;  // 44100 / 100 = 441 Hz; egész számú periódus, így nincs kattanás a körbeforduláskor
constexpr float kAmplitude = 0.25f;  // a teljes skála negyede, hogy ne legyen túl hangos
constexpr uint32_t kReportMs = 5000;

AudioOutputI2S* out = nullptr;
int16_t table[kPeriodSamples];
size_t pos = 0;
uint32_t written = 0;  // a riport óta kiírt minták
uint32_t lastReportMs = 0;

void loadPins(int& bck, int& lrck, int& din) {
  if (!LittleFS.begin(false)) {
    LOGLN("[dactest] LittleFS mount failed, default pins in use");
    return;
  }
  File f = LittleFS.open("/config.json", "r");
  if (!f) {
    LOGLN("[dactest] /config.json not found, default pins in use");
    return;
  }
  JsonDocument d;
  DeserializationError err = deserializeJson(d, f);
  f.close();
  if (err) {
    LOGF("[dactest] config.json: %s, default pins in use\n", err.c_str());
    return;
  }
  if (d["i2s"]["bck"].is<int>()) bck = d["i2s"]["bck"].as<int>();
  if (d["i2s"]["lrck"].is<int>()) lrck = d["i2s"]["lrck"].as<int>();
  if (d["i2s"]["din"].is<int>()) din = d["i2s"]["din"].as<int>();
  LOGLN("[dactest] pins from config.json");
}

void setup() {
  LOG_BEGIN(115200);
  delay(300);
  LOGLN("[dactest] DAC sine test");

  int bck = CFG_I2S_BCK, lrck = CFG_I2S_LRCK, din = CFG_I2S_DIN;
  loadPins(bck, lrck, din);

  for (int i = 0; i < kPeriodSamples; i++) {
    table[i] = (int16_t)(sinf(2.0f * PI * i / kPeriodSamples) * kAmplitude * 32767.0f);
  }

  out = new AudioOutputI2S();
  out->SetPinout(bck, lrck, din);
  out->SetLsbJustified(true);  // left-justified: nincs 1 bites eltolás a LRCK élhez képest (Philips I2S helyett)
  out->SetChannels(2);
  out->SetRate(kRateHz);
  if (!out->begin()) {
    LOGLN("[dactest] I2S start failed");
    return;
  }
  LOGF("[dactest] BCK=%d LRCK=%d DIN=%d, %d Hz, %d Hz sine on both channels\n", bck, lrck, din, kRateHz,
       kRateHz / kPeriodSamples);
  lastReportMs = millis();
}

void loop() {
  if (!out) {
    delay(1000);
    return;
  }

  int16_t s[2] = {table[pos], table[pos]};
  if (out->ConsumeSample(s)) {
    if (++pos == kPeriodSamples) pos = 0;
    written++;
  } else {
    delay(1);  // a DMA puffer tele (kb. 100 ms); 1 ms várakozás bőven elég
  }

  uint32_t now = millis();
  if (now - lastReportMs >= kReportMs) {
    // 44100 Hz-en ~220500 minta / 5000 ms: ha ennyi, az I2S óra jó ütemben fut.
    LOGF("[dactest] %u samples / %u ms\n", (unsigned)written, (unsigned)(now - lastReportMs));
    written = 0;
    lastReportMs = now;
  }
}
