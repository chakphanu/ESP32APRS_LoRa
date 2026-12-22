#pragma once
constexpr int RF_MODE_LoRa = 1, RF_MODE_AIS = 3;
struct RadioMock { int mode = RF_MODE_LoRa; };
struct Configuration { RadioMock rf, rf1; };
extern Configuration config;
