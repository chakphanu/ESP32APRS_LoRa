#pragma once
#include "config.h"
enum class AtSource { Serial, Bluetooth, Mqtt, Message };
std::string handleATCommand(std::string cmd, AtSource source, size_t replyLimit);
