#pragma once

#include <cstdint>
#include <vector>

namespace test {
struct Bus {
    bool running = false;
    bool failBegin = false;
    unsigned failBegins = 0;
    unsigned starts = 0;
    unsigned repeatedBegins = 0;
    int sda = -1;
    int scl = -1;
    uint32_t clock = 0;
};
extern Bus buses[2];
extern bool probeNack;
extern unsigned probes;
extern unsigned pmuCalls;
extern unsigned voltageReads;
extern unsigned percentReads;
extern unsigned takeAttempts[2];
extern uint32_t nowMs;
extern bool otherTask;
extern void (*probeHook)();
extern void (*delayHook)(unsigned long ms);
extern void (*railHook)(unsigned rail, bool on);
extern std::vector<unsigned long> delays;
void checkHeld(unsigned controller);
void checkClean();
void loseBus(unsigned controller);
}
