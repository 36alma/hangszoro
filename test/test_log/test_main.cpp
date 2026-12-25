// src/Log.h: dev buildben naplóz, prodban a Serial el sem indul.
#include "Testing.h"

void logInDev(int& calls);
void logInProd(int& calls);

void setUp() { fake::resetBase(); }
void tearDown() {}

void test_dev_build_logs() {
  int calls = 0;
  logInDev(calls);
  TEST_ASSERT_EQUAL_UINT32(115200, fake::serialBaud);
  CHECK_TEXT("[boot] hangszoro\n[ws] 10.0.0.5:1\n", fake::serialOut);
}

void test_prod_build_is_silent_and_does_no_work() {
  int calls = 0;
  logInProd(calls);
  TEST_ASSERT_EQUAL_UINT32(0, fake::serialBaud);
  CHECK_TEXT("", fake::serialOut);
  TEST_ASSERT_EQUAL(0, calls);  // az argumentumok sem értékelődnek ki
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_dev_build_logs);
  RUN_TEST(test_prod_build_is_silent_and_does_no_work);
  return UNITY_END();
}
