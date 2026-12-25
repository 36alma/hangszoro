#include "DeviceConfig.h"

#include "Provision.h"
#include "config_defaults.h"

namespace {
constexpr const char* kSaved = "beallitas";    // mindkét tárhelyen
constexpr const char* kTrial = "proba";        // a többi csak az NVS-ben
constexpr const char* kTries = "proba_n";
constexpr const char* kMaxRev = "max_rev";
constexpr const char* kFailed = "bukott_rev";
constexpr const char* kImported = "import";
constexpr const char* kUserFile = "config.json";  // a kábelen feltöltött fájl (uploadfs)

struct TextField {
  const char* name;
  std::string Settings::*member;
  bool network;  // hálózatról is átírható
};
constexpr TextField kTexts[] = {
    {"hostname", &Settings::hostname, true}, {"ssid", &Settings::ssid, true},
    {"pass", &Settings::pass, true},         {"ssid2", &Settings::ssid2, true},
    {"pass2", &Settings::pass2, true},       {"ip", &Settings::ip, true},
    {"mask", &Settings::mask, true},         {"gateway", &Settings::gateway, true},
    {"dns", &Settings::dns, true},           {"host", &Settings::host, true},
    {"token", &Settings::token, true},       {"name", &Settings::name, false},
    {"path", &Settings::path, false},        {"key", &Settings::key, false},
};
struct NumberField {
  const char* name;
  int Settings::*member;
  bool network;
};
constexpr NumberField kNumbers[] = {
    {"port", &Settings::port, true}, {"bck", &Settings::bck, false}, {"lrck", &Settings::lrck, false},
    {"din", &Settings::din, false},  {"lsb", &Settings::lsb, false}, {"sda", &Settings::sda, false},
    {"scl", &Settings::scl, false},
};

void apply(JsonObjectConst json, Settings& settings, bool networkOnly) {
  for (const TextField& field : kTexts)
    if ((field.network || !networkOnly) && json[field.name].is<const char*>())
      settings.*field.member = json[field.name].as<std::string>();
  for (const NumberField& field : kNumbers)
    if ((field.network || !networkOnly) && json[field.name].is<int>())
      settings.*field.member = json[field.name].as<int>();
}

// Rekord: 16 hexa jegy ellenőrző összeg, majd a JSON.
std::string pack(const Settings& settings, uint32_t generation) {
  JsonDocument json;
  for (const TextField& field : kTexts) json[field.name] = settings.*field.member;
  for (const NumberField& field : kNumbers) json[field.name] = settings.*field.member;
  json["rev"] = settings.rev;
  json["gen"] = generation;
  std::string text;
  serializeJson(json, text);
  return provision::hex(platform::sha256(text)).substr(0, 16) + text;
}

bool unpack(const std::string& record, Settings& settings, uint32_t& generation) {
  if (record.size() < 18) return false;
  std::string text = record.substr(16);
  JsonDocument json;
  if (provision::hex(platform::sha256(text)).substr(0, 16) != record.substr(0, 16) || deserializeJson(json, text))
    return false;
  settings = Settings::defaults();
  apply(json.as<JsonObjectConst>(), settings, false);
  settings.rev = json["rev"] | (uint32_t)0;
  generation = json["gen"] | (uint32_t)0;
  return true;
}

uint32_t number(Storage& storage, const char* name) {
  std::string value;
  return storage.read(name, value) ? (uint32_t)strtoul(value.c_str(), nullptr, 10) : 0;
}
}  // namespace

Settings Settings::defaults() {
  Settings s;
  s.name = CFG_DEVICE_NAME;
  s.hostname = CFG_DEVICE_HOSTNAME;
  s.ssid = CFG_WIFI_SSID;
  s.pass = CFG_WIFI_PASSWORD;
  s.ip = CFG_NET_IP;
  s.mask = CFG_NET_MASK;
  s.gateway = CFG_NET_GATEWAY;
  s.dns = CFG_NET_DNS;
  s.host = CFG_ENDPOINT_HOST;
  s.port = CFG_ENDPOINT_PORT;
  s.path = CFG_ENDPOINT_PATH;
  s.token = CFG_ENDPOINT_TOKEN;
  s.bck = CFG_I2S_BCK;
  s.lrck = CFG_I2S_LRCK;
  s.din = CFG_I2S_DIN;
  s.lsb = CFG_I2S_LSBJUSTIFIED;
  s.sda = CFG_OLED_SDA;
  s.scl = CFG_OLED_SCL;
  return s;
}

bool DeviceConfig::load(Storage& storage, const char* name, Settings& settings, uint32_t& generation) {
  std::string record;
  return storage.read(name, record) && unpack(record, settings, generation);
}

void DeviceConfig::begin(bool readOnly) {
  readOnly_ = readOnly;
  Settings first, second;
  uint32_t firstGen = 0, secondGen = 0;
  bool inNvs = load(nvs_, kSaved, first, firstGen), inFile = load(files_, kSaved, second, secondGen);
  if (inNvs && (!inFile || firstGen >= secondGen)) {
    saved_ = first;
    generation_ = firstGen;
    source_ = "nvs";
  } else if (inFile) {
    saved_ = second;
    generation_ = secondGen;
    source_ = "fajl";
  } else {
    saved_ = Settings::defaults();
    source_ = "alap";
  }
  if (!readOnly_) {
    // a hiányzó, sérült vagy lemaradt másolat pótlása
    if (inNvs || inFile) {
      std::string record = pack(saved_, generation_);
      if (!inNvs || firstGen != generation_) nvs_.write(kSaved, record);
      if (!inFile || secondGen != generation_) files_.write(kSaved, record);
    }
    importFile();
  }
  active_ = saved_;
  maxRev_ = std::max(number(nvs_, kMaxRev), saved_.rev);
  failedRev_ = number(nvs_, kFailed);

  Settings trial;
  uint32_t generation = 0;
  if (readOnly_ || !load(nvs_, kTrial, trial, generation)) return;
  maxRev_ = std::max(maxRev_, trial.rev);
  uint32_t tries = number(nvs_, kTries) + 1;
  if (tries > kTrialBoots) {
    revert();
    return;
  }
  nvs_.write(kTries, std::to_string(tries));
  active_ = trial;
  trial_ = true;
}

// A kábelen feltöltött config.json egyszer, a tartalma változásakor kerül át. Az üres mező nem ír felül semmit.
void DeviceConfig::importFile() {
  std::string text, seen;
  if (!files_.read(kUserFile, text)) return;
  std::string mark = provision::hex(platform::sha256(text)).substr(0, 16);
  if (generation_ > 0 && nvs_.read(kImported, seen) && seen == mark) return;
  JsonDocument json;
  if (deserializeJson(json, text) || !json.is<JsonObject>()) return;
  Settings next = saved_;
  auto take = [](JsonVariantConst value, std::string& target) {
    if (value.is<const char*>() && *value.as<const char*>()) target = value.as<std::string>();
  };
  auto takeNumber = [](JsonVariantConst value, int& target) {
    if (value.is<int>()) target = value.as<int>();
  };
  take(json["device"]["name"], next.name);
  take(json["device"]["hostname"], next.hostname);
  take(json["wifi"]["ssid"], next.ssid);
  take(json["wifi"]["password"], next.pass);
  if (json["net"]["ip"].is<const char*>()) next.ip = json["net"]["ip"].as<std::string>();  // üresen: DHCP
  take(json["net"]["mask"], next.mask);
  take(json["net"]["gateway"], next.gateway);
  take(json["net"]["dns"], next.dns);
  take(json["endpoint"]["host"], next.host);
  take(json["endpoint"]["path"], next.path);
  take(json["endpoint"]["token"], next.token);
  takeNumber(json["endpoint"]["port"], next.port);
  takeNumber(json["i2s"]["bck"], next.bck);
  takeNumber(json["i2s"]["lrck"], next.lrck);
  takeNumber(json["i2s"]["din"], next.din);
  if (json["i2s"]["lsbJustified"].is<bool>()) next.lsb = json["i2s"]["lsbJustified"].as<bool>();
  takeNumber(json["oled"]["sda"], next.sda);
  takeNumber(json["oled"]["scl"], next.scl);
  if (save(next)) {
    nvs_.write(kImported, mark);
    source_ = "config.json";
  }
}

// Igaz, ha legalább az egyik másolat elkészült; a másikat a következő indulás pótolja.
bool DeviceConfig::save(const Settings& settings) {
  std::string record = pack(settings, generation_ + 1);
  bool first = nvs_.write(kSaved, record), second = files_.write(kSaved, record);
  if (!first && !second) return false;
  generation_++;
  saved_ = settings;
  return true;
}

bool DeviceConfig::accept(uint32_t rev, const std::string& json, const std::string& host, int port) {
  JsonDocument content;
  if (readOnly_ || trial_ || rev <= maxRev_ || deserializeJson(content, json) || !content.is<JsonObject>()) return false;
  Settings next = saved_;
  if (!host.empty()) next.host = host;
  if (port > 0) next.port = port;
  apply(content.as<JsonObjectConst>(), next, true);
  next.rev = rev;
  if (!next.usable()) return false;
  nvs_.erase(kTries);
  return nvs_.write(kTrial, pack(next, 0));
}

void DeviceConfig::confirm() {
  if (readOnly_) return;
  bool moved = active_.host != saved_.host || active_.port != saved_.port;
  // a próba csak a mentés után törölhető: áramszünetnél így a következő indulás újra megerősíti
  if ((trial_ || moved) && !save(active_)) return;
  if (trial_) {
    nvs_.erase(kTrial);
    nvs_.erase(kTries);
    trial_ = false;
  }
  if (failedRev_) {
    nvs_.erase(kFailed);
    failedRev_ = 0;
  }
}

void DeviceConfig::revert() {
  Settings trial;
  uint32_t generation = 0;
  if (load(nvs_, kTrial, trial, generation)) {
    nvs_.write(kMaxRev, std::to_string(std::max(maxRev_, trial.rev)));
    nvs_.write(kFailed, std::to_string(trial.rev));
    maxRev_ = std::max(maxRev_, trial.rev);
    failedRev_ = trial.rev;
  }
  nvs_.erase(kTrial);
  nvs_.erase(kTries);
  active_ = saved_;
  trial_ = false;
}

void DeviceConfig::tryServer(const std::string& host, int port) {
  active_.host = host;
  active_.port = port;
}

bool DeviceConfig::change(const std::function<void(Settings&)>& edit) {
  if (readOnly_) return false;
  Settings next = saved_;
  edit(next);
  if (!save(next)) return false;
  nvs_.erase(kTrial);  // a kábeles parancs erősebb egy futó próbánál
  nvs_.erase(kTries);
  trial_ = false;
  active_ = next;
  return true;
}
