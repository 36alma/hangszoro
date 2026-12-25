#pragma once
// NVS: név -> bájtsor. A tartalom az „újraindítást” is túléli, amíg a teszt nem törli.
#include <cstring>
#include <map>
#include <string>

namespace fake {
inline std::map<std::string, std::string> nvs;
inline bool nvsFails = false;
}  // namespace fake

class Preferences {
 public:
  bool begin(const char*, bool) { return !fake::nvsFails; }
  bool isKey(const char* name) { return fake::nvs.count(name) != 0; }
  size_t getBytesLength(const char* name) { return fake::nvs[name].size(); }
  size_t getBytes(const char* name, void* out, size_t size) {
    const std::string& value = fake::nvs[name];
    if (value.size() > size) return 0;
    memcpy(out, value.data(), value.size());
    return value.size();
  }
  size_t putBytes(const char* name, const void* data, size_t size) {
    if (fake::nvsFails) return 0;
    if (strlen(name) > 15) return 0;  // az NVS-kulcs legfeljebb 15 karakter
    fake::nvs[name] = std::string(static_cast<const char*>(data), size);
    return size;
  }
  bool remove(const char* name) { return fake::nvs.erase(name) != 0; }
};
