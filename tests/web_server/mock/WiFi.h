#pragma once
struct WiFiMock { int localIP() const { return 0; } };
inline WiFiMock WiFi;
