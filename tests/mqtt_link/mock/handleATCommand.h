#pragma once

#include "main.h"

enum class AtSource { Mqtt };
String handleATCommand(String command, AtSource source, size_t replyLimit);
