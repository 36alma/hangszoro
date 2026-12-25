#pragma once
// Rajzvászon a teszthez: a kiírt szövegek és a tényleges képpontok a 128×64-es képen.
#include <cstring>
#include <string>
#include <vector>

#include "Wire.h"

inline const uint8_t u8g2_font_6x10_tf[] = {6}, u8g2_font_logisoso16_tn[] = {9};  // az első bájt: karakterszélesség
constexpr int U8G2_R0 = 0, U8X8_PIN_NONE = 255;

namespace fake {
struct Screen {
  struct Text {
    int x, y;
    std::string text;
  };
  std::vector<Text> texts;
  bool pixels[64][128] = {};
  int frames = 0;
  int textOutside = 0, pixelsOutside = 0;  // ami lelóg a képről
  int address = 0, contrast = 0;
  uint32_t busClock = 0;
  bool powerSave = true;
  // Egy sor (a szöveg alapvonala szerint), balról jobbra összefűzve.
  std::string line(int y) const {
    std::string out;
    for (const Text& t : texts)
      if (t.y == y) out += t.text;
    return out;
  }
  int filled(int x0, int y0, int x1, int y1) const {
    int count = 0;
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++) count += pixels[y][x];
    return count;
  }
};
inline Screen screen;
}  // namespace fake

class U8G2 {
 public:
  void begin() {}
  void setI2CAddress(uint8_t address) { fake::screen.address = address; }
  void setBusClock(uint32_t hz) { fake::screen.busClock = hz; }
  void setPowerSave(uint8_t on) { fake::screen.powerSave = on; }
  void setContrast(uint8_t value) { fake::screen.contrast = value; }
  void setFont(const uint8_t* font) { width_ = font[0]; }
  int getStrWidth(const char* text) { return (int)strlen(text) * width_; }
  void clearBuffer() {
    fake::screen.texts.clear();
    memset(fake::screen.pixels, 0, sizeof fake::screen.pixels);
  }
  void sendBuffer() { fake::screen.frames++; }
  void drawStr(int x, int y, const char* text) {
    fake::screen.texts.push_back({x, y, text});
    if (x < 0 || y < 0 || y > 64 || x + getStrWidth(text) > 128) fake::screen.textOutside++;
  }
  void drawBox(int x, int y, int w, int h) {
    for (int r = 0; r < h; r++) drawHLine(x, y + r, w);
  }
  void drawFrame(int x, int y, int w, int h) {
    drawHLine(x, y, w), drawHLine(x, y + h - 1, w), drawVLine(x, y, h), drawVLine(x + w - 1, y, h);
  }
  void drawHLine(int x, int y, int w) {
    for (int i = 0; i < w; i++) pixel(x + i, y);
  }
  void drawVLine(int x, int y, int h) {
    for (int i = 0; i < h; i++) pixel(x, y + i);
  }
  void drawLine(int x0, int y0, int x1, int y1) { pixel(x0, y0), pixel(x1, y1); }

 private:
  static void pixel(int x, int y) {
    if (x < 0 || y < 0 || x > 127 || y > 63) fake::screen.pixelsOutside++;
    else fake::screen.pixels[y][x] = true;
  }
  int width_ = 6;
};
class U8G2_SH1106_128X64_NONAME_F_HW_I2C : public U8G2 {
 public:
  U8G2_SH1106_128X64_NONAME_F_HW_I2C(int, int) {}
};
