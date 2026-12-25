#include "Stats.h"

namespace {
// Megszakításból íródnak: belső memóriában kell lenniük.
DRAM_ATTR volatile uint32_t gUnderruns = 0;
DRAM_ATTR volatile bool gLive = false;  // csak szóló hangnál számít kihagyásnak az üres DMA-puffer

// A driver akkor hívja, amikor egy DMA-puffer úgy telt le, hogy nem írtunk bele újat (kb. 13 ms hang).
bool IRAM_ATTR onOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
  if (gLive) gUnderruns = gUnderruns + 1;
  return false;
}
}  // namespace

uint32_t TapOutput::underruns() { return gUnderruns; }

bool TapOutput::begin() {
  gLive = false;
  if (!AudioOutputI2S::begin()) return false;
  // a könyvtár minden stop() után új csatornát nyit, ezért a figyelőt is mindig újra be kell kötni;
  // ezt a driver csak álló csatornán engedi
  i2s_event_callbacks_t callbacks = {};
  callbacks.on_send_q_ovf = onOverflow;
  i2s_channel_disable(_tx_handle);
  i2s_channel_register_event_callback(_tx_handle, &callbacks, nullptr);
  return i2s_channel_enable(_tx_handle) == ESP_OK;
}

bool TapOutput::stop() {
  gLive = false;
  return AudioOutputI2S::stop();
}

void TapOutput::heard() { gLive = true; }
