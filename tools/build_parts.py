# Leaves the source files of a part out of a build whose flags do not ask for it, so that the
# files need no condition of their own. The -D flags of platformio.ini stay the only choice.
import os

Import("env")

DISPLAY = ("OLED", "ST7735_160x80")

# Files and folders (with a final slash), and the flags of which one builds them.
PARTS = (
    (DISPLAY, ("src/display/compass.cpp", "src/display/fonts.cpp", "src/display/popup.cpp",
               "src/display/queue.cpp", "src/display/screens/")),
    (("BLUETOOTH",), ("src/commands/bt.cpp",)),
    (("LOG_FILE",), ("src/storage/log.cpp", "src/storage/log_format.cpp",
                     "src/storage/log_ring.cpp", "src/storage/log_store.cpp")),
    (("MQTT",), ("src/network/mqtt.cpp", "src/settings/mqtt.cpp")),
    (("PPPOS",), ("src/network/ppp.cpp", "src/network/ppp_link.cpp")),
    (("SDCARD",), ("src/storage/sd.cpp",)),
)

# A renamed file must not slip into every build.
for _, paths in PARTS:
    for path in paths:
        if not os.path.exists(os.path.join(env.subst("$PROJECT_DIR"), path)):
            raise SystemExit("build_parts.py: no such file or folder: " + path)


def left_out(build_env, node):
    defines = {str(item[0] if isinstance(item, (list, tuple)) else item)
               for item in build_env.get("CPPDEFINES", [])}
    source = node.srcnode().get_abspath().replace(os.sep, "/")
    for flags, paths in PARTS:
        for path in paths:
            if (("/" + path) in source if path.endswith("/") else source.endswith("/" + path)):
                return node if defines.intersection(flags) else None
    return node


env.AddBuildMiddleware(left_out, "*")
