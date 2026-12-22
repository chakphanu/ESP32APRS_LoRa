# Sourced by the radio tests. Sets `sources` to the library files in $lib that
# library.cpp does not include. fake_hal.cpp stands in for radio_hal.cpp.
mapfile -d '' sources < <(find "$lib" -maxdepth 1 -type f -name '*.cpp' ! -name LibAPRS.cpp ! -name radio_init.cpp \
    ! -name radio_receive.cpp ! -name radio_rf1.cpp ! -name radio_rf2.cpp ! -name radio_hal.cpp ! -name KISS.cpp -print0 | sort -z)
