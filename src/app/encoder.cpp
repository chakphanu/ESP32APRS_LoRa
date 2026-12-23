#include "encoder.h"
#include "board/profile.h"

#include <Arduino.h>
#include "main.h"
#include "display/runtime.h"

namespace {

const int8_t KNOBDIR[] = {
    0, -1, 1, 0,
    1, 0, 0, -1,
    -1, 0, 0, 1,
    0, 1, -1, 0};

volatile int8_t _oldState;

volatile long _position;        // Internal position (4 times _positionExt)
volatile long _positionExt;     // External position
volatile long _positionExtPrev; // External position (used only for direction checking)

portMUX_TYPE muxKey = portMUX_INITIALIZER_UNLOCKED;
int encoder0Pos = 0;
int encoder0PosPrev = 0;
void IRAM_ATTR doEncoder()
{
    portENTER_CRITICAL_ISR(&muxKey);
    int sig1 = digitalRead(fw::board::profile.encoder.a);
    int sig2 = digitalRead(fw::board::profile.encoder.b);
    int8_t thisState = sig1 | (sig2 << 1);

    if (_oldState != thisState)
    {
        _position += KNOBDIR[thisState | (_oldState << 2)];
        _oldState = thisState;
        _positionExt = _position >> 2;
        if (_positionExtPrev != _positionExt)
        {
            if (_positionExtPrev > _positionExt)
            {
                encoder0Pos--;
            }
            else if (_positionExtPrev < _positionExt)
            {
                encoder0Pos++;
            }
            _positionExtPrev = _positionExt;
        }
    }
    portEXIT_CRITICAL_ISR(&muxKey);
}

} // namespace

void startEncoder()
{
    if constexpr (fw::board::hasEncoder)
    {
        attachInterrupt(fw::board::profile.encoder.a, doEncoder, CHANGE);
        attachInterrupt(fw::board::profile.encoder.b, doEncoder, CHANGE);
    }
}

void setEncoderPage(uint8_t page)
{
    if constexpr (fw::board::hasEncoder)
        encoder0PosPrev = encoder0Pos = page;
}

void serviceEncoder()
{
    if constexpr (fw::board::hasEncoder)
    {
        if (encoder0PosPrev == encoder0Pos)
            return;
        if (encoder0Pos > 7)
            encoder0Pos = 0;
        if (encoder0Pos < 0)
            encoder0Pos = 7;
        curTab = (uint8_t)encoder0Pos; // Set current tab
        encoder0PosPrev = encoder0Pos;
        selectDisplayPage();
    }
}
