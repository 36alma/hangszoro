#pragma once
// A hangszóró beállítása, két független helyen (NVS és LittleFS), próbaidővel.
//
// - Ha az egyik másolat megsérül, a másikból helyreáll.
// - Az új beállítás először csak próba. Ha 3 percen belül nem éri el vele a szervert, visszaáll a régi.
// - Áramszünet egyik lépésnél sem hagy félkész állapotot: egy újraindítás mindig folytatni tudja.

#include <ArduinoJson.h>

#include <functional>
#include <string>

#include "Platform.h"

struct Settings {
  // hálózatról is átírható mezők
  std::string hostname, ssid, pass, ssid2, pass2, ip, mask, gateway, dns, host, token;
  int port = 0;
  // csak kábelről
  std::string name, path, key;  // key: a hangszóró saját kulcsa, hexában
  int bck = 0, lrck = 0, din = 0, lsb = 0, sda = 0, scl = 0;
  uint32_t rev = 0;  // a szervertől kapott beállítás sorszáma

  static Settings defaults();  // include/config_defaults.h
  bool usable() const { return !ssid.empty(); }
};

class DeviceConfig {
 public:
  static constexpr uint32_t kTrialMs = 180000;
  static constexpr int kTrialBoots = 3;  // ennyi indulás után a próba akkor is véget ér, ha mindig újraindul

  DeviceConfig(Storage& nvs, Storage& files) : nvs_(nvs), files_(files) {}

  // Induláskor. `readOnly`: egy még nem igazolt firmware a beállításhoz nem nyúlhat.
  void begin(bool readOnly = false);
  void release() { readOnly_ = false; }  // az új firmware bizonyított

  const Settings& active() const { return active_; }
  bool onTrial() const { return trial_; }
  uint32_t maxRev() const { return maxRev_; }        // a legnagyobb sorszám, amit már láttunk
  uint32_t failedRev() const { return failedRev_; }  // a sikertelen próba, amíg a szerver nem tud róla

  // Új beállítás próbára. `host`/`port`: a segítő szerver címe, ha a tartalom mást nem mond.
  // Igaz, ha átvettük: ekkor újra kell indulni.
  bool accept(uint32_t rev, const std::string& json, const std::string& host = "", int port = 0);
  void confirm();  // a szerver nyugtázta, amivel most futunk
  void revert();   // vissza a régire; utána újra kell indulni

  void tryServer(const std::string& host, int port);            // csak a memóriában, a confirm() menti
  bool change(const std::function<void(Settings&)>& edit);      // kábeles parancs: azonnal végleges
  std::string source() const { return source_; }                // honnan jött: nvs, fajl, config.json, alap

 private:
  bool save(const Settings& settings);
  bool load(Storage& storage, const char* name, Settings& settings, uint32_t& generation);
  void importFile();

  Storage& nvs_;
  Storage& files_;
  Settings saved_, active_;
  uint32_t generation_ = 0, maxRev_ = 0, failedRev_ = 0;
  bool trial_ = false, readOnly_ = false;
  std::string source_;
};
