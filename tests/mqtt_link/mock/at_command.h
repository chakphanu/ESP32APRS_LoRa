#pragma once

#include "main.h"

enum class AtSource { Serial, Bluetooth, Mqtt, Message };
String handleATCommand(String command, AtSource source, size_t replyLimit);
