#pragma once
struct WiFiMock
{
    bool up = false;
    bool isConnected() const { return up; }
    int RSSI() const { return -61; }
};
inline WiFiMock WiFi;
struct EspMock
{
    unsigned getFreeHeap() const { return 100500; }
    unsigned getHeapSize() const { return 300000; }
    unsigned getFreePsram() const { return 7000000; }
    unsigned getPsramSize() const { return 8000000; }
    unsigned getCpuFreqMHz() const { return 240; }
};
inline EspMock ESP;
