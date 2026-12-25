#pragma once
// Fájlrendszer a memóriában.
#include <map>
#include <string>

#include "Arduino.h"

namespace fake {
inline std::map<std::string, std::string> files;
inline bool mounts = true;           // sikerül-e a csatolás formázás nélkül
inline bool formatted = false;
inline size_t diskFree = 1000000;    // ennyi bájt fér még el
}  // namespace fake

class File {
 public:
  File() = default;
  File(const std::string& path, bool writing) : path_(path), valid_(true), writing_(writing) {}
  explicit operator bool() const { return valid_; }
  bool isDirectory() const { return false; }
  size_t size() const { return fake::files[path_].size(); }
  int read() { return at_ < size() ? (uint8_t)fake::files[path_][at_++] : -1; }
  size_t read(uint8_t* out, size_t count) { return readBytes(reinterpret_cast<char*>(out), count); }
  size_t readBytes(char* out, size_t count) {
    count = std::min(count, size() - at_);
    memcpy(out, fake::files[path_].data() + at_, count);
    at_ += count;
    return count;
  }
  size_t write(const uint8_t* data, size_t count) {
    if (!writing_) return 0;
    count = std::min(count, fake::diskFree);
    fake::files[path_].append(reinterpret_cast<const char*>(data), count);
    return count;
  }
  void close() { valid_ = false; }

 private:
  std::string path_;
  size_t at_ = 0;
  bool valid_ = false, writing_ = false;
};

struct FakeLittleFS {
  bool begin(bool format) {
    if (!fake::mounts && format) {
      fake::files.clear();
      fake::mounts = fake::formatted = true;
    }
    return fake::mounts;
  }
  bool exists(const String& path) { return fake::files.count(path.c_str()) != 0; }
  File open(const String& path, const char* mode) {
    bool writing = *mode == 'w';
    if (!writing && !exists(path)) return File();
    if (writing) fake::files[path.c_str()].clear();
    return File(path.c_str(), writing);
  }
  bool rename(const String& from, const String& to) {
    if (!exists(from)) return false;
    fake::files[to.c_str()] = fake::files[from.c_str()];
    return remove(from);
  }
  bool remove(const String& path) { return fake::files.erase(path.c_str()) != 0; }
};
inline FakeLittleFS LittleFS;
