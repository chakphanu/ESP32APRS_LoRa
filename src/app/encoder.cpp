#include "encoder.h"
#include "board/profile.h"

#include <Arduino.h>
#include "display/runtime.h"

namespace {

DRAM_ATTR const int8_t KNOBDIR[] = {
    0, -1, 1, 0,
    1, 0, 0, -1,
    -1, 0, 0, 1,
    0, 1, -1, 0};

// Four quadrature steps per page. Unsigned wrap preserves both phase and page.
constexpr uint8_t stepsPerPage = 4;
constexpr uint8_t pageCount = 8;
uint8_t oldState;
uint8_t position;
portMUX_TYPE muxKey = portMUX_INITIALIZER_UNLOCKED;

class EncoderGuard
{
public:
    EncoderGuard() { portENTER_CRITICAL(&muxKey); }
    ~EncoderGuard() { portEXIT_CRITICAL(&muxKey); }
    EncoderGuard(const EncoderGuard &) = delete;
    EncoderGuard &operator=(const EncoderGuard &) = delete;
};

void IRAM_ATTR doEncoder()
{
    portENTER_CRITICAL_ISR(&muxKey);
    int sig1 = digitalRead(fw::board::profile.encoder.a);
    int sig2 = digitalRead(fw::board::profile.encoder.b);
    int8_t thisState = sig1 | (sig2 << 1);

    if (oldState != thisState)
    {
        position += KNOBDIR[thisState | (oldState << 2)];
        oldState = thisState;
    }
    portEXIT_CRITICAL_ISR(&muxKey);
}

} // namespace

void attachEncoder()
{
    attachInterrupt(fw::board::profile.encoder.a, doEncoder, CHANGE);
    attachInterrupt(fw::board::profile.encoder.b, doEncoder, CHANGE);
}

void placeEncoder(uint8_t page)
{
    const EncoderGuard guard;
    position = page * stepsPerPage + position % stepsPerPage;
}

void showEncoderPage()
{
    uint8_t page;
    {
        const EncoderGuard guard;
        page = position / stepsPerPage % pageCount;
    }

    if (curTab == page)
        return;
    curTab = page;
    selectDisplayPage();
}
