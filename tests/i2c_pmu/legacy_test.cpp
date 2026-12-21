#include "board/pmu_bus.h"
#include <cassert>

int main()
{
    uint16_t mv = 123;
    int percent = 17;
    assert(!fw::board::readPmuBattery(&mv, &percent));
    assert(mv == 123 && percent == 17);
}
