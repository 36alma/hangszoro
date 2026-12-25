#pragma once
// A FreeRTOS-nak a firmware által használt része. A taszkok nem indulnak el: a teszt lépteti őket (fake::run).

#include "../Fake.h"

using TaskHandle_t = void*;
using BaseType_t = int;
using TickType_t = uint32_t;
constexpr BaseType_t pdPASS = 1, pdFAIL = 0;
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))  // az Arduino-ESP32-ben 1 tick = 1 ms
#define portNUM_PROCESSORS (fake::cores)

inline void vTaskDelay(TickType_t ticks) { fake::delay(ticks); }

inline BaseType_t xTaskCreatePinnedToCore(void (*body)(void*), const char* name, uint32_t stack, void*, uint32_t priority,
                                          TaskHandle_t* handle, int core) {
  if (fake::taskFails) return pdFAIL;
  fake::tasks.push_back({body, name, stack, priority, core});
  if (handle) *handle = reinterpret_cast<TaskHandle_t>(fake::tasks.size());
  return pdPASS;
}
inline BaseType_t xTaskCreateUniversal(void (*body)(void*), const char* name, uint32_t stack, void* parameter,
                                       uint32_t priority, TaskHandle_t* handle, int core) {
  return xTaskCreatePinnedToCore(body, name, stack, parameter, priority, handle, core);
}
inline uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t) { return fake::stackFree; }
inline uint32_t ulTaskGetIdleRunTimeCounterForCore(int core) { return fake::idleUs[core]; }
