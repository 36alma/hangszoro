#pragma once
// MP3-dekóder helyett: minden 418 bájtból egy 1152 mintás keret lesz.
#include "AudioFileSource.h"
#include "AudioOutputI2S.h"

namespace fake {
struct Mp3 {
  bool beginFails = false;
  int begins = 0, stops = 0;
  uint32_t frameUs = 5000;  // egy keret dekódolási ideje
  void (*status)(void*, int, const char*) = nullptr;
};
inline Mp3 mp3;
}  // namespace fake

class AudioGeneratorMP3 {
 public:
  bool begin(AudioFileSource* source, AudioOutput* output) {
    if (fake::mp3.beginFails) return false;
    fake::mp3.begins++;
    source_ = source;
    output_ = output;
    output_->SetRate(44100);
    output_->SetChannels(1);
    return running_ = output_->begin();
  }
  bool loop() {
    uint8_t frame[418];
    if (source_->read(frame, sizeof frame) < sizeof frame) return running_ = false;
    fake::us += fake::mp3.frameUs;
    int16_t sample[2] = {1000, 1000};
    for (int i = 0; i < 1152; i++) output_->ConsumeSample(sample);
    return true;
  }
  bool stop() {
    fake::mp3.stops++;
    output_->stop();
    return running_ = false, true;
  }
  bool isRunning() { return running_; }
  bool RegisterStatusCB(void (*callback)(void*, int, const char*), void*) { return fake::mp3.status = callback, true; }

 private:
  AudioFileSource* source_ = nullptr;
  AudioOutput* output_ = nullptr;
  bool running_ = false;
};
