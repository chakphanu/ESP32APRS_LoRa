#pragma once

#ifdef BLUETOOTH
#if defined(CONFIG_IDF_TARGET_ESP32)
class BluetoothSerial;
extern BluetoothSerial SerialBT;
#endif
void bluetooth_init();
#endif
