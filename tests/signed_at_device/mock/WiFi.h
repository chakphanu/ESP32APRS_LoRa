#pragma once
enum wifi_power_t : int {};
struct { void setTxPower(wifi_power_t) {} } static WiFi;
