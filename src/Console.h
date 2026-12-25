#pragma once
// USB-s parancsok (115200 baud), prod buildben is: így egy lenullázódott hangszóró újratöltés nélkül menthető.
// Titkot soha nem ír ki.

#include <string>

#include "DeviceConfig.h"
#include "Provision.h"

namespace console {
// Egy parancssor végrehajtása; a válasz a kiírandó szöveg. `status`: az „allapot” parancshoz a hálózat állása.
// `restart` igaz lesz, ha a változáshoz újra kell indulni.
std::string run(const std::string& line, DeviceConfig& config, const Identity& me, const std::string& status,
                bool& restart);
}  // namespace console
