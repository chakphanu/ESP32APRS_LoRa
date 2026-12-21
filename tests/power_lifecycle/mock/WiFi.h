#pragma once
constexpr int WIFI_OFF = 0;
struct FakeWiFi
{
    bool isConnected() const { return false; }
    int softAPgetStationNum() const { return 0; }
    void disconnect(bool);
    void persistent(bool);
    void mode(int);
};
extern FakeWiFi WiFi;
