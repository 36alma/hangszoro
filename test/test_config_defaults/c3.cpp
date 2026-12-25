// A platformio.ini env:c3 kapcsolóival (az egyezésüket a test/python/test_project.py ellenőrzi).
#define CFG_I2S_BCK 4
#define CFG_I2S_LRCK 6
#define CFG_I2S_DIN 5
#include "config_defaults.h"

void c3Pins(int& bck, int& lrck, int& din) {
  bck = CFG_I2S_BCK;
  lrck = CFG_I2S_LRCK;
  din = CFG_I2S_DIN;
}
