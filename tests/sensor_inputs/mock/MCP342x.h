#pragma once
#include "Wire.h"

struct MCP342x {
    inline static uint8_t resetStatus = 0;
    static uint8_t generalCallReset() {
        events.push_back({"mcp.reset", 0, 0, Wire.mutex.held, millis()});
        ioPoint("mcp.reset", 0);
        return resetStatus;
    }
};
