#pragma once
// A gépi tesztek közös „világa”: virtuális óra, soros port, taszkok. A valódi src/*.cpp fájlok fordulnak le,
// csak az ESP32-es könyvtárak helyett ennek a mappának a fájljai felelnek.
//
// Az idő magától nem telik: a delay() és a vTaskDelay() lépteti, így egy 3 perces próbaidő is azonnal lefut.

#include <climits>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fake {
struct Restarted {};  // az esp_restart() ezt dobja: a valódi hívás sem tér vissza
struct StopTask {};   // egy végtelen taszk megállítása

inline uint64_t us = 0;
inline uint64_t ms() { return us / 1000; }
inline void advance(uint64_t milliseconds) { us += milliseconds * 1000; }

// Ennyi vTaskDelay() után áll meg a taszk; -1: soha.
inline int delaysLeft = -1;
inline std::function<void()> onDelay;

inline void delay(uint64_t milliseconds) {
  advance(milliseconds);
  if (onDelay) onDelay();
  if (delaysLeft > 0 && --delaysLeft == 0) throw StopTask();
}

// Egy végtelen ciklusú taszk futtatása `loops` várakozásig. Igaz, ha közben újraindította az eszközt.
inline bool run(void (*task)(void*), int loops) {
  bool restarted = false;
  delaysLeft = loops;
  try {
    task(nullptr);
  } catch (const StopTask&) {
  } catch (const Restarted&) {
    restarted = true;
  }
  delaysLeft = -1;
  return restarted;
}

// Igaz, ha a hívás újraindította az eszközt.
inline bool restarts(const std::function<void()>& call) {
  try {
    call();
  } catch (const Restarted&) {
    return true;
  }
  return false;
}

struct Task {
  void (*body)(void*);
  std::string name;
  uint32_t stack, priority;
  int core;
};
inline std::vector<Task> tasks;
inline bool taskFails = false;
inline const Task* task(const std::string& name) {
  for (const Task& t : tasks)
    if (t.name == name) return &t;
  return nullptr;
}

inline std::string serialOut, serialIn;
inline unsigned long serialBaud = 0;  // 0: a Serial el sem indult

inline std::map<int, int> pins;       // digitalRead(); alapból magas (a gombok aktív alacsonyak)
inline std::map<int, int> pinModes;

inline int cores = 2;
inline bool psram = true;
inline uint32_t idleUs[2] = {0, 0};   // az üresjárati taszk futásideje
inline uint32_t stackFree = 1000;
inline uint32_t heapInternal = 150000, heapMinimum = 90000, heapLargest = 70000, heapPsram = 1500000;
inline float temperature = 54.54f;
inline uint32_t randomSeed = 1;
inline int resetReason = 1;           // esp_reset_reason_t
inline uint8_t mac[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0x03};  // az ESP32_PROTOKOLL.md mintaadata

inline void resetBase() {
  us = 0;
  delaysLeft = -1;
  onDelay = nullptr;
  tasks.clear();
  taskFails = false;
  serialOut.clear();
  serialIn.clear();
  serialBaud = 0;
  pins.clear();
  pinModes.clear();
  cores = 2;
  psram = true;
  idleUs[0] = idleUs[1] = 0;
  stackFree = 1000;
  heapInternal = 150000;
  temperature = 54.54f;
  resetReason = 1;
}
}  // namespace fake
