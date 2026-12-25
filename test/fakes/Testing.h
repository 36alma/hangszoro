#pragma once
// Közös segédek a tesztekhez.

#include <unity.h>

#include <string>

#include "Fake.h"

// std::string és const char* összehasonlítása, bájtra pontosan
#define CHECK_TEXT(expected, actual)                                    \
  do {                                                                  \
    const std::string want_(expected), got_(actual);                    \
    TEST_ASSERT_EQUAL_STRING(want_.c_str(), got_.c_str());              \
    TEST_ASSERT_EQUAL_size_t(want_.size(), got_.size());                \
  } while (0)
#define CHECK_HAS(part, text) TEST_ASSERT_TRUE_MESSAGE(has(text, part), (std::string("hiányzik: ") + part + "\n" + (text)).c_str())
#define CHECK_LACKS(part, text) TEST_ASSERT_FALSE_MESSAGE(has(text, part), (std::string("nem lehetne benne: ") + part).c_str())

inline bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
inline int countOf(const std::string& text, const std::string& part) {
  int count = 0;
  for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) count++;
  return count;
}
