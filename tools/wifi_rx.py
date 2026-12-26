"""Link the received WiFi data through src/network/wifi_rx.cpp.

PlatformIO runs this as an extra script of every environment.
"""
Import("env")

# While the core libraries are built again, the program of the build has no code of ours.
if env.get("ARDUINO_LIB_COMPILE_FLAG") != "Build":
    env.Append(LINKFLAGS=["-Wl,--wrap=esp_pbuf_allocate"])
