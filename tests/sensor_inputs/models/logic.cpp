#include "worker.h"
#include "board/digital_input.h"
#include <algorithm>
#include <cstring>

namespace sensor_test {

bool testLogic(const std::string &test)
{
    using namespace fw::board::fake;
    const auto count = [](const char *kind, int pin) {
        return std::count_if(events.begin(), events.end(), [&](const Event &e) {
            return e.bus == pin && !std::strcmp(e.kind, kind);
        });
    };
    setupRow(0, PORT_LOGIC, 8, 1);
    if (test == "logic_first") setupRow(1, PORT_LOGIC, 9, 1);
    if (test == "logic_pulse") setupRow(1, PORT_CNT_0, 8, 1);
    if (test == "logic_invalid") config.sensor[0].address = 264;
    initialize(true);
    if (test == "logic_invalid")
        return !sampleRow(0) && !sen[0].visable && logic == 0 && !count("pin.mode", 8);

    if (test == "logic_claim") {
        rejectLogic = 8;
        if (sampleRow(0) || sen[0].visable || logic || count("logic.read", 8)) return false;
        rejectLogic = -1;
    }
    if (!sampleRow(0) || !sen[0].visable || sen[0].sample != 1 ||
        count("logic.claim", 8) != 1 || count("pin.mode", 8) != 1)
        return false;
    if (test == "logic_claim") return true;
    low = uint64_t{1} << 8;
    if (test == "logic_level")
        return sampleRow(0) && sen[0].sample == 0 && count("pin.mode", 8) == 1 &&
               count("logic.read", 8) == 2 && count("logic.claim", 8) == 1;
    if (test == "logic_first") {
        if (!sampleRow(1) || sen[0].sample != 0 || sen[1].visable || count("pin.mode", 9))
            return false;
        config.sensor[0].enable = false;
        return sampleRow(1) && sen[1].sample == 1 && count("logic.release", 8) == 1 &&
               count("logic.read", 9) == 1;
    }
    if (test == "logic_cleanup") {
        failRead = failLogicRelease = 8;
        if (sampleRow(0) || !logic) return false;
        failRead = failLogicRelease = -1;
        return sampleRow(0) && sen[0].sample == 0 && count("logic.release", 8) == 1 &&
               count("logic.claim", 8) == 2;
    }
    if (test == "logic_retry") {
        auto old = sen[0];
        failRead = 8;
        if (sampleRow(0)) return false;
        old.timeTick = millis() + 30000;
        if (!sameRuntime(old, sen[0]) || logic) return false;
        failRead = -1;
        return sampleRow(0) && sen[0].sample == 0 && count("logic.claim", 8) == 2;
    }
    if (test == "logic_release") {
        failLogicRelease = 8;
        config.sensor[0].address = 9;
        if (sampleRow(0) || count("pin.mode", 9) || sen[0].visable) return false;
        failLogicRelease = -1;
        return sampleRow(0) && count("logic.release", 8) == 1 &&
               count("logic.claim", 9) == 1 && logic == (uint64_t{1} << 9);
    }
    if (test == "logic_pulse") {
        pulsePin(8, 2);
        config.sensor[0].enable = false;
        initialize(false);
        pulsePin(8, 3);
        now_ms = 11000; // The counter started at 0.
        return !logic && count("logic.release", 8) == 1 && sampleRow(1) &&
               sen[1].sample == 5 / (now_ms / 1000.0) && count("attachInterrupt", 8) == 1 &&
               count("detachInterrupt", 8) == 0;
    }
    return false;
}

} // namespace sensor_test
