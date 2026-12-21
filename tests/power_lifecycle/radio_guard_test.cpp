#include <atomic>
#include <cassert>
#include <cstdio>
#include <type_traits>
#include <vector>

enum class Event { RadioTake, FifoTake, RadioGive, FifoGive };
static std::vector<Event> events;

struct Mutex
{
    Event take, give;
    bool available = true;
    bool held = false;
};

static Mutex radio{Event::RadioTake, Event::RadioGive};
static Mutex fifo{Event::FifoTake, Event::FifoGive};
static Mutex *radioMutex = &radio;
static Mutex *fifoMutex = &fifo;
constexpr int pdTRUE = 1;

static int xSemaphoreTakeRecursive(Mutex *mutex, int wait)
{
    assert(mutex && wait == 0 && !mutex->held);
    events.push_back(mutex->take);
    if (!mutex->available)
        return 0;
    mutex->held = true;
    return pdTRUE;
}

static void xSemaphoreGiveRecursive(Mutex *mutex)
{
    assert(mutex && mutex->held);
    events.push_back(mutex->give);
    mutex->held = false;
}

#include "radio_guard.inc"

static_assert(!std::is_copy_constructible<RadioRestoreGuard>::value);
static_assert(!std::is_copy_assignable<RadioRestoreGuard>::value);
static_assert(!std::is_move_constructible<RadioRestoreGuard>::value);
static_assert(!std::is_move_assignable<RadioRestoreGuard>::value);

static void success()
{
    events.clear();
    {
        const RadioRestoreGuard guard;
        assert(guard && radio.held && fifo.held);
    }
    assert(!radio.held && !fifo.held);
    const std::vector<Event> expected{Event::RadioTake, Event::FifoTake, Event::FifoGive, Event::RadioGive};
    assert(events == expected);
}

static void radioBusy()
{
    events.clear();
    radio.available = false;
    {
        const RadioRestoreGuard guard;
        assert(!guard && !radio.held && !fifo.held);
    }
    assert(events == std::vector<Event>{Event::RadioTake});
    radio.available = true;
    success();
}

static void fifoBusy()
{
    events.clear();
    fifo.available = false;
    {
        const RadioRestoreGuard guard;
        // Release the first acquisition even while the failed guard lives.
        assert(!guard && !radio.held && !fifo.held);
    }
    const std::vector<Event> expected{Event::RadioTake, Event::FifoTake, Event::RadioGive};
    assert(events == expected);
    fifo.available = true;
    success();
}

static void unavailableMutex()
{
    radioMutex = nullptr;
    events.clear();
    {
        const RadioRestoreGuard guard;
        assert(!guard && !radio.held && !fifo.held);
    }
    assert(events.empty());
    radioMutex = &radio;
    fifoMutex = nullptr;
    events.clear();
    {
        const RadioRestoreGuard guard;
        assert(!guard && !radio.held && !fifo.held);
    }
    const std::vector<Event> expected{Event::RadioTake, Event::RadioGive};
    assert(events == expected);
    fifoMutex = &fifo;
    success();
}

#ifdef RF2
static void rf2Async()
{
    // The actual handoff flag can be active after the RF2 enable setting
    // is switched off and the poll task has dropped radioMutex.
    rf2TxActive = true;
    events.clear();
    {
        const RadioRestoreGuard guard;
        assert(!guard && !radio.held && !fifo.held);
    }
    const std::vector<Event> expected{Event::RadioTake, Event::RadioGive};
    assert(events == expected);
    rf2TxActive = false;
    success();
}
#endif

int main()
{
    radioBusy();
    fifoBusy();
    unavailableMutex();
#ifdef RF2
    rf2Async();
#endif
    for (int i = 0; i < 1000; ++i)
        success();
    puts("Radio restore guard: nonblocking acquisition, rollback and 1000 releases passed");
}
