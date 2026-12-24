#pragma once
#include <cassert>
#include <NimBLEDevice.h>
inline void ble_gatts_stop()
{
    assert(!gatt.entries);
    gatt.reserved = 0;
}
