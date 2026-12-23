#include "pzem.h"

namespace fw::sensor::pzem {
namespace {

ModbusQuery query(uint16_t address)
{
    // The PZEM-004T v3 has its measurements in the input registers. Its holding registers
    // are the alarm threshold and the address.
    // Users report 160 ms at most until the answer, and now and then none at all.
    return {address, 0, 9, ModbusFunction::ReadInput, 500, true};
}

} // namespace

const ModbusDriver driver = {
    [](unsigned, uint16_t address) { return query(address); },
    [](unsigned, uint16_t type) { return measurement(type); },
};

} // namespace fw::sensor::pzem
