"""Link task creation through src/board/ipc_stack.cpp.

PlatformIO runs this as an extra script of every environment.
"""
Import("env")

env.Append(LINKFLAGS=["-Wl,--wrap=xTaskCreatePinnedToCore"])
