#define HANGSZORO_SERIAL_LOG 1  // mint az env:dev
#include "Log.h"
void logInDev(int& calls) {
  LOG_BEGIN(115200);
  LOGLN("[boot] hangszoro");
  LOGF("[ws] %s:%d\n", "10.0.0.5", ++calls);
}
