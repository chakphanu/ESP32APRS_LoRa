#include "Arduino.h"
#include "app/encoder.h"
#include "display/runtime.h"
#include <cassert>

uint8_t curTab;
namespace {
constexpr auto pins = fw::board::profile.encoder;
void (*onA)();
void (*onB)();
portMUX_TYPE *sharedMux;
bool turnAfterRead;
int state;
int draws;

void edge(int next)
{
    const int changed = state ^ next;
    assert(changed == 1 || changed == 2);
    state = next;
    (changed == 1 ? onA : onB)();
}

void forward()
{
    edge(2);
    edge(3);
    edge(1);
    edge(0);
}

void backward()
{
    edge(1);
    edge(3);
    edge(2);
    edge(0);
}
} // namespace

void attachInterrupt(int pin, void (*handler)(), int mode)
{
    assert(mode == CHANGE && (pin == pins.a || pin == pins.b));
    (pin == pins.a ? onA : onB) = handler;
}

int digitalRead(int pin)
{
    assert(sharedMux && *sharedMux);
    return pin == pins.a ? state & 1 : state >> 1;
}

void portENTER_CRITICAL(portMUX_TYPE *mux)
{
    assert(!*mux && (!sharedMux || sharedMux == mux));
    sharedMux = mux;
    *mux = true;
}

void portENTER_CRITICAL_ISR(portMUX_TYPE *mux) { portENTER_CRITICAL(mux); }

void portEXIT_CRITICAL_ISR(portMUX_TYPE *mux)
{
    assert(sharedMux == mux && *mux);
    *mux = false;
}

void portEXIT_CRITICAL(portMUX_TYPE *mux)
{
    portEXIT_CRITICAL_ISR(mux);
    if (turnAfterRead)
    {
        turnAfterRead = false;
        forward();
    }
}

void selectDisplayPage()
{
    assert(sharedMux && !*sharedMux);
    ++draws;
}

int main()
{
    startEncoder();
    assert(onA && onB);
    curTab = 7;
    setEncoderPage(curTab);
    serviceEncoder();
    assert(draws == 0);

    forward();
    forward();
    serviceEncoder();
    assert(curTab == 1 && draws == 1);
    backward();
    backward();
    backward();
    serviceEncoder();
    assert(curTab == 6 && draws == 2);

    // An interrupt immediately after the snapshot must survive the current draw.
    forward();
    turnAfterRead = true;
    serviceEncoder();
    assert(curTab == 7 && draws == 3 && !turnAfterRead);
    serviceEncoder();
    assert(curTab == 0 && draws == 4);
    serviceEncoder();
    assert(draws == 4);

    // Preserve a partial detent when setup selects the initial page.
    edge(2);
    edge(3);
    curTab = 6;
    setEncoderPage(curTab);
    edge(1);
    serviceEncoder();
    assert(curTab == 6 && draws == 4);
    edge(0);
    serviceEncoder();
    assert(curTab == 7 && draws == 5);

    curTab = 0;
    setEncoderPage(curTab);
    backward();
    serviceEncoder();
    assert(curTab == 7 && draws == 6);
    forward();
    serviceEncoder();
    assert(curTab == 0 && draws == 7);
}
