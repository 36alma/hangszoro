#pragma once
// Tárhely a memóriában, állítható hibákkal és áramszünettel.

#include <map>
#include <string>

#include "Platform.h"

struct PowerCut {};

class MemoryStorage : public Storage {
 public:
  std::map<std::string, std::string> items;
  bool broken = false;  // az írás nem sikerül
  int writes = 0;

  // Ennyi írás vagy törlés után megy el az áram (mindkét tárhelyre közösen); -1: soha.
  static inline int stepsLeft = -1;

  bool read(const char* name, std::string& value) override {
    auto found = items.find(name);
    if (found == items.end()) return false;
    value = found->second;
    return true;
  }
  bool write(const char* name, const std::string& value) override {
    step();
    if (broken) return false;
    writes++;
    items[name] = value;
    return true;
  }
  void erase(const char* name) override {
    step();
    if (!broken) items.erase(name);
  }

 private:
  static void step() {
    if (stepsLeft == 0) throw PowerCut();
    if (stepsLeft > 0) stepsLeft--;
  }
};
