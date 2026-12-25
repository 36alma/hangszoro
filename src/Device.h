#pragma once
// A hangszóró hálózati oldala: Wi-Fi, mérések küldése, segítségkérés, frissítés, USB-s parancsok.
// Egyetlen, alacsony prioritású taszk a 0-s magon; a hanghoz csak a számlálókon át kapcsolódik.

#include <Arduino.h>

#include "DeviceConfig.h"
#include "Telemetry.h"

namespace device {
void begin();                      // a setup() elején: a frissítés állapota és a beállítás betöltése
const Settings& settings();        // induláskor rögzített beállítás (tűk, név, token)
void start();                      // Wi-Fi és a küldő taszk; a hang nélkül is működik
void watch(TaskHandle_t task);     // ennek a taszknak a szabad veremméretét is jelentjük

StreamMeter& stream();
PlayMeter& play();
uint64_t now();                    // indulás óta eltelt ezredmásodperc
int rssi();                        // a legutóbb mért jelerősség
uint32_t fillMs();                 // a pufferben lévő hang hossza
void event(const char* type, const char* text);  // egyéb hiba, rövid szöveggel

// A szerver mostani címe. A `seen` a hívó által utoljára látott változat; igaz, ha azóta változott.
bool serverChanged(uint32_t& seen, String& host, uint16_t& port);
bool rejected();                   // a szerver most elutasít: ritkábban érdemes próbálkozni
}  // namespace device
