#pragma once
// Az ESP8266Audio I2S-kimenete: megjegyzi, mit kapott.
#include <vector>

#include "Arduino.h"
#include "driver/i2s_std.h"

namespace fake {
struct I2s {
  int bck = -1, lrck = -1, din = -1, rate = 0, channels = 0, begins = 0;
  bool lsb = false, running = false;
  float gain = 1;
  bool beginFails = false;
  bool full = false;                   // tele a DMA: a minta nem fér be
  std::vector<int16_t> left, right;    // amit kiírtunk
};
inline I2s i2s;
}  // namespace fake

class AudioOutput {
 public:
  virtual ~AudioOutput() = default;
  virtual bool SetRate(int) { return true; }
  virtual bool SetChannels(int) { return true; }
  virtual bool begin() { return false; }
  virtual bool ConsumeSample(int16_t*) { return false; }
  virtual bool stop() { return false; }
  bool SetGain(float gain) { return fake::i2s.gain = gain, true; }
};

class AudioOutputI2S : public AudioOutput {
 public:
  bool SetPinout(int bck, int lrck, int din) {
    fake::i2s.bck = bck, fake::i2s.lrck = lrck, fake::i2s.din = din;
    return true;
  }
  bool SetLsbJustified(bool on) { return fake::i2s.lsb = on, true; }
  bool SetRate(int hz) override { return fake::i2s.rate = hz, true; }
  bool SetChannels(int channels) override { return fake::i2s.channels = channels, true; }
  bool begin() override {
    if (fake::i2s.beginFails) return false;
    fake::i2s.begins++;
    channel_ = 1;
    fake::i2sCallbacks = {};  // minden begin() új csatornát nyit, figyelő nélkül
    return fake::i2s.running = true;
  }
  bool stop() override { return channel_ = 0, fake::i2s.running = false, true; }
  bool ConsumeSample(int16_t sample[2]) override {
    if (!fake::i2s.running || fake::i2s.full) return false;
    fake::i2s.left.push_back(sample[0]);
    fake::i2s.right.push_back(sample[1]);
    return true;
  }

 private:
  int channel_ = 0;

 protected:
  i2s_chan_handle_t _tx_handle = &channel_;
};
