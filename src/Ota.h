#pragma once
// Frissítés hálózatról: letöltés a másik programpartícióra, ellenőrzés, újraindulás.
// Az új verzió 3 percet kap, hogy elérje a szervert; ha nem sikerül, vagy újraindulgat, visszaáll az előző.

#include <functional>
#include <string>

#include "DeviceConfig.h"
#include "Provision.h"

namespace ota {
constexpr uint32_t kProofMs = 180000;

enum class State {
  kIdle,      // nincs folyamatban frissítés
  kUnproven,  // új verzió fut, de még nem érte el a szervert
  kReverted,  // az új verzió nem vált be, megint a régi fut
};

const char* version();                 // a most futó firmware verziója
State begin(Storage& nvs);             // a setup() első lépése
const std::string& target();           // a frissítés célverziója (kUnproven és kReverted állapotban)
void prove(Storage& nvs);              // az új verzió elérte a szervert: végleges
void forget(Storage& nvs);             // a szerver megtudta a visszaállást
[[noreturn]] void rollBack();          // vissza az előző verzióra

// Letöltés és telepítés. `progress`: időnként meghívjuk a százalékkal; ha hamisat ad, megszakítjuk.
// Siker után újra kell indulni; hibánál az `error` a felületen is megjelenő szöveg.
bool install(Storage& nvs, const Offer& offer, const Settings& settings, const std::function<bool(int)>& progress,
             std::string& error);
}  // namespace ota
