"""Link the received WiFi data through src/network/wifi_rx.cpp.

PlatformIO runs this as an extra script of every environment.
"""
Import("env")

env.Append(LINKFLAGS=["-Wl,--wrap=esp_pbuf_allocate"])
