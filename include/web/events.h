#pragma once

#include "radio/rx_info.h"

class String;

void handle_ws(const String &tnc2, const rfRxInfoType &rf, bool active);
