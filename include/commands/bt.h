#pragma once

#ifdef BLUETOOTH
#if defined(CONFIG_IDF_TARGET_ESP32)
class BluetoothSerial;
extern BluetoothSerial SerialBT;
#else
#include <cstddef>
// Bytes that one notification delivers to every connected peer. BLE cuts the rest.
size_t bleReplyLimit();
#endif
void bluetooth_init();
#endif
