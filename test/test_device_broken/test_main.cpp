// Az env:hibas build: elindul, de nem jelentkezik a szervernél, ezért magától vissza kell állnia.
#define HANGSZORO_BROKEN 1
#include "../../src/Device.cpp"
#include "DeviceWorld.h"

void setUp() {
  factoryNew();
  configure();
}
void tearDown() {}

void test_broken_build_rolls_itself_back() {
  serverAnswers();
  fake::ota.running = 1;
  fake::ota.boot = 1;
  fake::ota.pendingVerify = true;
  powerOn();
  CHECK_TEXT("0.0.0-hibas", ota::version());
  wifiUp();
  TEST_ASSERT_FALSE(runFor(179000));
  TEST_ASSERT_TRUE(runFor(2000));
  TEST_ASSERT_EQUAL(0, fake::requests.size());  // a szerver nem hallott róla
  TEST_ASSERT_TRUE(fake::ota.markedInvalid);
  TEST_ASSERT_EQUAL(0, fake::ota.boot);         // az előző verzió indul
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_broken_build_rolls_itself_back);
  return UNITY_END();
}
