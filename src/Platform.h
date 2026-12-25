#pragma once
// A hardverhez kötött alapműveletek. Az ESP32-es megvalósítás a Platform.cpp, a gépi próbáé külön fájl:
// így a protokoll, a beállítás és a mérések kódja a gépen is lefordul és kipróbálható.
//
// Az std::string itt tetszőleges bájtsort is jelent.

#include <cstddef>
#include <cstdint>
#include <string>

namespace platform {
std::string hmacSha256(const std::string& key, const std::string& message);  // 32 bájt
std::string sha256(const std::string& data);                                 // 32 bájt
std::string sha1(const std::string& data);                                   // 20 bájt
std::string randomBytes(size_t count);
}  // namespace platform

// Egy tárhely: név -> bájtsor. A write() vagy teljesen megtörténik, vagy a régi érték marad:
// áramszünet után sincs félkész adat.
class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool read(const char* name, std::string& value) = 0;
  virtual bool write(const char* name, const std::string& value) = 0;
  virtual void erase(const char* name) = 0;
};
