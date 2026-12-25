#include "Console.h"

#include <vector>

namespace {
constexpr size_t kMinKeyLength = 16;  // ennél rövidebb kulcsot a szerver sem fogad el
constexpr const char* kHelp =
    "Parancsok:\n"
    "  kulcs <enroll_key>                    a szerver config.json-jában lévő közös kulcs\n"
    "  wifi <nev> <jelszo>                   szóköz esetén idézőjelben: wifi \"Iskola 2\" jelszo\n"
    "  wifi2 <nev> <jelszo>                  tartalék Wi-Fi; wifi2 torol: tartalék nélkül\n"
    "  ip <cim> <maszk> <atjaro> <dns>       fix cím; ip dhcp: a hálózattól kap címet\n"
    "  szerver <cim> [port]\n"
    "  allapot                               titkok nélkül\n"
    "  torol nvs | torol fajl                az egyik beállításmásolat törlése (próbához)\n"
    "  ujraindit";

// Szavakra bontás; az idézőjeles rész egy szó.
std::vector<std::string> split(const std::string& line) {
  std::vector<std::string> words;
  bool inside = false, quoted = false;
  for (char c : line) {
    if (c == '"') {
      if (!inside) words.emplace_back();
      inside = true;
      quoted = !quoted;
    } else if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
      inside = false;
    } else {
      if (!inside) words.emplace_back();
      inside = true;
      words.back() += c;
    }
  }
  return words;
}

bool isIpv4(const std::string& text) {
  int parts = 0, value = -1;
  for (size_t i = 0; i <= text.size(); i++) {
    char c = i < text.size() ? text[i] : '.';
    if (c == '.') {
      if (value < 0 || value > 255) return false;
      parts++;
      value = -1;
    } else if (c >= '0' && c <= '9') {
      value = (value < 0 ? 0 : value) * 10 + (c - '0');
      if (value > 255) return false;
    } else {
      return false;
    }
  }
  return parts == 4;
}

std::string state(const DeviceConfig& config, const Identity& me, const std::string& status) {
  const Settings& s = config.active();
  auto set = [](const std::string& secret) { return secret.empty() ? "nincs" : "van"; };
  return "Azonosító: " + me.uuid + " (" + me.mac + ")\nKulcs: " + set(s.key) + ", token: " + set(s.token) +
         "\nWi-Fi: \"" + s.ssid + "\", jelszó: " + set(s.pass) + ", tartalék: " +
         (s.ssid2.empty() ? "nincs" : "\"" + s.ssid2 + "\"") + "\nIP: " +
         (s.ip.empty() ? "DHCP" : s.ip + " / " + s.mask + ", átjáró " + s.gateway + ", DNS " + s.dns) +
         "\nSzerver: " + s.host + ":" + std::to_string(s.port) + "\nBeállítás: " + std::to_string(s.rev) +
         ". változat, forrás: " + config.source() + (config.onTrial() ? ", PRÓBAIDŐ" : "") + "\n" + status;
}
}  // namespace

std::string console::run(const std::string& line, DeviceConfig& config, const Identity& me, const std::string& status,
                         bool& restart) {
  std::vector<std::string> words = split(line);
  restart = false;
  if (words.empty()) return "";
  const std::string command = words[0];
  const size_t count = words.size() - 1;
  auto save = [&](const std::function<void(Settings&)>& edit) -> std::string {
    restart = config.change(edit);
    return restart ? "Rendben, elmentve. Újraindulok." : "HIBA: most nem menthető (egy frissítés próbaideje, vagy hibás tárhely).";
  };
  if (command == "allapot" && count == 0) return state(config, me, status);
  if (command == "ujraindit" && count == 0) {
    restart = true;
    return "Újraindulok.";
  }
  if (command == "kulcs" && count == 1) {
    if (words[1].size() < kMinKeyLength) return "HIBA: a kulcs legalább 16 karakter.";
    return save([&](Settings& s) { s.key = provision::hex(provision::deviceKey(words[1], me.uuid)); });
  }
  if (command == "wifi2" && count == 1 && words[1] == "torol")
    return save([](Settings& s) { s.ssid2 = s.pass2 = ""; });
  if ((command == "wifi" || command == "wifi2") && (count == 1 || count == 2)) {
    std::string password = count == 2 ? words[2] : "";
    if (words[1].empty() || words[1].size() > 32) return "HIBA: a Wi-Fi neve 1–32 bájt.";
    if (!password.empty() && (password.size() < 8 || password.size() > 63)) return "HIBA: a jelszó 8–63 karakter.";
    return save([&](Settings& s) {
      (command == "wifi" ? s.ssid : s.ssid2) = words[1];
      (command == "wifi" ? s.pass : s.pass2) = password;
    });
  }
  if (command == "ip" && count == 1 && words[1] == "dhcp")
    return save([](Settings& s) { s.ip = s.mask = s.gateway = s.dns = ""; });
  if (command == "ip" && count == 4) {
    for (size_t i = 1; i <= 4; i++)
      if (!isIpv4(words[i])) return "HIBA: érvénytelen cím: " + words[i];
    return save([&](Settings& s) {
      s.ip = words[1];
      s.mask = words[2];
      s.gateway = words[3];
      s.dns = words[4];
    });
  }
  if (command == "szerver" && (count == 1 || count == 2)) {
    int port = count == 2 ? atoi(words[2].c_str()) : config.active().port;
    if (port < 1 || port > 65535) return "HIBA: a port 1–65535.";
    return save([&](Settings& s) {
      s.host = words[1];
      s.port = port;
    });
  }
  return kHelp;
}
