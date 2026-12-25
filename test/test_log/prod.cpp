#define HANGSZORO_SERIAL_LOG 0  // mint az env:prod
#include "Log.h"
void logInProd(int& calls) {
  LOG_BEGIN(115200);
  LOGLN("[boot] hangszoro");
  LOGF("[ws] %s:%d\n", "10.0.0.5", ++calls);
  if (calls) LOGLN("a makró egyetlen utasítás: if után is használható");
  else calls = 0;
}
