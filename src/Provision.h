#pragma once
// A szerverrel közös aláírás és titkosítás. A szerver oldali párja: services/devices/sealed.py.
// A hangszóró a közös kulcsot (enroll_key) nem tárolja, csak a belőle képzett sajátját.

#include <ArduinoJson.h>

#include <initializer_list>
#include <string>

#include "Platform.h"

struct Identity {
  std::string mac;   // aa:bb:cc:dd:ee:ff
  std::string uuid;  // a MAC-ból képzett, állandó azonosító
  std::string key;   // 32 bájt, vagy üres, ha a hangszóró még nem kapott kulcsot

  bool keyed() const { return key.size() == 32; }
};

struct HelpReply {
  std::string status;  // waiting, ready, here, paused
  std::string host;    // a szerver aláírt címe
  int port = 0;
};

struct Offer {
  std::string version, sha256;
  uint32_t size = 0;
  bool valid() const { return size > 0; }
};

namespace provision {
std::string hex(const std::string& bytes);
std::string unhex(const std::string& text);  // hibás szövegre üres
std::string uuidFor(const std::string& mac);
std::string deviceKey(const std::string& enrollKey, const std::string& uuid);
std::string sign(const std::string& key, std::initializer_list<std::string> parts);
bool same(const std::string& a, const std::string& b);  // időzítésbiztos összehasonlítás

// Bizonyítja a szervernek, hogy a kulcsunk egyezik; a kulcs maga nem megy el.
std::string proof(const Identity& me, const std::string& bootId);

// Lezárt beállítás kinyitása; hamis, sérült vagy másnak szóló dobozra false.
bool open(const Identity& me, const std::string& requestNonce, JsonObjectConst box, std::string& plain);

std::string helpRequest(const Identity& me, const std::string& version, const std::string& reason, uint32_t rev,
                        const std::string& nonce);
// A válasz ellenőrzése; a doboz (ha van) a `document["box"]` alatt marad.
bool readReply(const Identity& me, const std::string& nonce, const std::string& datagram, JsonDocument& document,
               HelpReply& reply);

// Csak a saját kulcsunkkal aláírt frissítési ajánlat érvényes.
bool readOffer(const Identity& me, JsonObjectConst update, Offer& offer);

// A szerverrel közös mintaadat. Ha eltér, a titkosítás hibás, és hálózatról semmit nem fogadunk el.
bool selfTest();
}  // namespace provision
