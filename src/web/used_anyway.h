#pragma once

namespace fw::web {

// What uses a UART, an I2C bus or the own network while its setting "enable" is off, or
// nullptr. key and row name a group of settings; rows count from 0. The caller holds a Read.
const char *usedAnyway(const char *key, unsigned row);

} // namespace fw::web
