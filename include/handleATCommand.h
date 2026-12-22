#ifndef AT_COMMAND_H
#define AT_COMMAND_H
#include <time.h>
#include <TimeLib.h>
#include <Arduino.h>

constexpr size_t atReplyLimit = 2048;

// replyLimit is the longest reply the transport delivers whole. Only
// AT+LOGREAD, which can leave rows out, keeps to it.
String handleATCommand(String cmd, size_t replyLimit = atReplyLimit);
#endif
