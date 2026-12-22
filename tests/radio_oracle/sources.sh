# Sourced by the radio tests. Sets `sources` to the library files in $lib that
# library.cpp does not include. fake_hal.cpp stands in for RadioHal.cpp.
mapfile -d '' sources < <(find "$lib" -maxdepth 1 -type f -name '*.cpp' ! -name LibAPRS.cpp ! -name RadioInit.cpp \
    ! -name RadioReceive.cpp ! -name RadioRf1.cpp ! -name RadioRf2.cpp ! -name RadioHal.cpp ! -name KISS.cpp -print0 | sort -z)
