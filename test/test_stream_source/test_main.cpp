// src/StreamSource.h: az MP3-puffer a WebSocket és a dekóder között.
#include <memory>

#include "Testing.h"

#include "StreamSource.h"

static std::unique_ptr<StreamSource> source;

void setUp() {
  fake::streamBufferFails = false;
  source.reset(new StreamSource(10));
}
void tearDown() { source.reset(); }

static size_t write(const char* text) { return source->write(reinterpret_cast<const uint8_t*>(text), strlen(text)); }
static std::string read(uint32_t count) {
  std::string out(count, '\0');
  out.resize(source->read(&out[0], count));
  return out;
}

void test_bytes_come_out_in_order() {
  TEST_ASSERT_TRUE(source->ok());
  TEST_ASSERT_EQUAL_size_t(10, source->capacity());
  TEST_ASSERT_EQUAL_size_t(5, write("abcde"));
  TEST_ASSERT_EQUAL_size_t(5, source->available());
  CHECK_TEXT("abc", read(3));
  write("fgh");
  CHECK_TEXT("defgh", read(100));  // kevesebbet ad, ha nincs több
  CHECK_TEXT("", read(1));
}

void test_full_buffer_takes_only_what_fits() {
  TEST_ASSERT_EQUAL_size_t(8, write("12345678"));
  TEST_ASSERT_EQUAL_size_t(2, write("abcd"));  // ebből látja a main.cpp a túlcsordulást
  TEST_ASSERT_EQUAL_size_t(0, write("x"));
  CHECK_TEXT("12345678ab", read(10));
}

void test_clear_empties_the_buffer() {
  write("abc");
  source->clear();
  TEST_ASSERT_EQUAL_size_t(0, source->available());
  write("uj");
  CHECK_TEXT("uj", read(10));
}

void test_it_looks_like_an_endless_open_file() {
  AudioFileSource& file = *source;
  TEST_ASSERT_TRUE(file.isOpen() && file.close());
  TEST_ASSERT_FALSE(file.seek(0, 0));
  TEST_ASSERT_EQUAL_UINT32(0, file.getSize() + file.getPos());
}

void test_out_of_memory_is_harmless() {
  fake::streamBufferFails = true;
  source.reset(new StreamSource(10));
  TEST_ASSERT_FALSE(source->ok());
  TEST_ASSERT_EQUAL_size_t(0, write("abc"));
  CHECK_TEXT("", read(3));
  TEST_ASSERT_EQUAL_size_t(0, source->available());
  source->clear();
}

void test_memory_is_given_back() {
  int before = fake::streamBuffers;
  source.reset(new StreamSource(10));
  TEST_ASSERT_EQUAL(before, fake::streamBuffers);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_bytes_come_out_in_order);
  RUN_TEST(test_full_buffer_takes_only_what_fits);
  RUN_TEST(test_clear_empties_the_buffer);
  RUN_TEST(test_it_looks_like_an_endless_open_file);
  RUN_TEST(test_out_of_memory_is_harmless);
  RUN_TEST(test_memory_is_given_back);
  return UNITY_END();
}
