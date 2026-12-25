#pragma once
// A hangszóró és a szerver párbeszéde: mikor küldünk, mit jelent a válasz, mikor kérünk segítséget.
// Hálózati hívás itt nincs, azt a Device.cpp végzi; így a döntések a gépen is kipróbálhatók.

#include <string>

#include "DeviceConfig.h"
#include "Provision.h"
#include "Telemetry.h"

class Agent {
 public:
  Agent(DeviceConfig& config, Telemetry& telemetry, const Identity& me, const std::string& version,
        const std::string& bootId);

  // Telemetria. A `now` mindenhol az indulás óta eltelt ezredmásodperc.
  bool postDue(uint64_t now);
  std::string body(uint64_t now);
  // `status`: a HTTP-kód, vagy 0, ha a szerver nem érhető el. Igaz: új beállítás van, újra kell indulni.
  bool answered(uint64_t now, int status, const std::string& reply);

  // Segítségkérés UDP-n, ha a telemetria nem jut be.
  bool helpDue(uint64_t now) const;
  std::string help(uint64_t now);
  bool heard(uint64_t now, const std::string& datagram);  // igaz: újra kell indulni

  bool trialOver(uint64_t now);  // letelt a próbaidő, visszaálltunk: újra kell indulni

  void hold(bool on) { held_ = on; }  // egy még nem igazolt firmware nem vehet át beállítást, és nem kér segítséget
  bool confirmed() const { return confirmed_; }  // ebben az indításban a szerver már fogadta a bemutatkozásunkat
  const std::string& trouble() const { return trouble_; }
  bool rejected() const { return rejected_; }

  Offer takeOffer();  // a felajánlott frissítés, egyszer

 private:
  std::string hello() const;
  std::string reason(uint64_t now) const;

  DeviceConfig& config_;
  Telemetry& telemetry_;
  const Identity& me_;
  std::string version_, bootId_, trouble_, nonce_;
  uint64_t nextPost_ = 0, nextHelp_ = 0, lastContact_ = 0, movedAt_ = 0;
  bool helloDue_ = true, helloSent_ = false, confirmed_ = false, held_ = false, rejected_ = false;
  std::string homeHost_;
  int homePort_ = 0;
  Offer offer_;
};
