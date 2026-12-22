#ifndef AT_COMMAND_H
#define AT_COMMAND_H
#include <time.h>
#include <TimeLib.h>
#include <Arduino.h>

constexpr size_t atReplyLimit = 2048;

// Where a command came from. A password or key is only told to the serial port,
// which needs a person at the device. The others get "***".
enum class AtSource { Serial, Bluetooth, Mqtt, Message };

// replyLimit is the longest reply the transport delivers whole. Only
// AT+LOGREAD, which can leave rows out, keeps to it.
String handleATCommand(String cmd, AtSource source, size_t replyLimit = atReplyLimit);
#endif
