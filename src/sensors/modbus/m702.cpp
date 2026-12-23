#include "m702.h"

namespace fw::sensor::m702 {
namespace {

ModbusQuery query(uint16_t address)
{
    return {address, 6, 5};
}

} // namespace

const ModbusDriver driver = {
    [](unsigned, uint16_t address) { return query(address); },
    [](unsigned, uint16_t type) { return measurement(type); },
};

} // namespace fw::sensor::m702
