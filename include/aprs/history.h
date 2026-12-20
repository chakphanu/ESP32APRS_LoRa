#pragma once

#include <stdint.h>

struct rfRxInfoStruct;

int pkgListUpdate(const char *call, const char *raw, uint16_t type, bool channel,
                  const rfRxInfoStruct *rf = nullptr);
