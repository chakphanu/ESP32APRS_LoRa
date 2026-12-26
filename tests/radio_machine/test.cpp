#include "radio_machine.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <thread>

using namespace fw::radio;

static constexpr uint32_t window = 60000;

static LinkFacts idle()
{
    return {true, true, false, false, false, false, 0};
}

static LinkFacts queued(bool useCad = false)
{
    LinkFacts facts = idle();
    facts.txQueued = true;
    facts.useCad = useCad;
    return facts;
}

static LinkFacts queuedAt(uint32_t ms, bool useCad = false)
{
    LinkFacts facts = queued(useCad);
    facts.txQueuedMs = ms;
    return facts;
}

static LinkFacts ready(bool txQueued = false)
{
    LinkFacts facts = idle();
    facts.frameReady = true;
    facts.txQueued = txQueued;
    return facts;
}

static LinkFacts disabled(LinkFacts facts)
{
    facts.enabled = false;
    return facts;
}

static LinkFacts missing(LinkFacts facts)
{
    facts.present = false;
    return facts;
}

// Brings a new machine to `state` through accepted events only.
static void bring(RadioMachine &link, LinkState state, uint32_t now)
{
    if (state == LinkState::Off)
        return;
    if (state == LinkState::Failed)
    {
        assert(link.fail(now, -2));
        return;
    }
    assert(link.arm(now, window));
    if (state == LinkState::Listening)
        return;
    assert(link.pause(now));
    if (state == LinkState::Transmitting)
        assert(link.startTx(now));
    assert(link.state() == state && link.refusals().count == 0);
}

// Listening again after a busy scan, with a backoff of 200 ms.
static void bringBusy(RadioMachine &link, uint32_t now)
{
    bring(link, LinkState::Paused, now);
    assert(link.cadGate().beforeScan(now) == CadStep::Scan);
    assert(!link.cadGate().afterScan(CadScan::Busy, now, 200));
    assert(link.arm(now, window));
}

static bool send(RadioMachine &link, LinkEvent event, uint32_t now)
{
    switch (event)
    {
    case LinkEvent::Close: return link.close(now);
    case LinkEvent::Arm: return link.arm(now, window);
    case LinkEvent::Pause: return link.pause(now);
    case LinkEvent::TxStart: return link.startTx(now);
    case LinkEvent::TxEnd: return link.endTx(now);
    case LinkEvent::Fail: return link.fail(now, -2);
    }
    return false;
}

// Every event in every state. A refused event changes nothing but the count.
static void checkRuleMatrix()
{
    constexpr LinkState states[] = {LinkState::Off, LinkState::Listening,
                                    LinkState::Paused, LinkState::Transmitting, LinkState::Failed};
    constexpr LinkEvent events[] = {LinkEvent::Close, LinkEvent::Arm, LinkEvent::Pause,
                                    LinkEvent::TxStart, LinkEvent::TxEnd, LinkEvent::Fail};
    constexpr int R = -1, Off = 0, Lst = 1, Psd = 2, Air = 3, Bad = 4;
    constexpr int expected[5][6] = {
        //            Close Arm  Pause Start End Fail
        /* Off */    {Off, Lst, R, R, R, Bad},
        /* Listen */ {Off, R, Psd, R, R, Bad},
        /* Paused */ {Off, Lst, R, Air, R, Bad},
        /* On air */ {Off, R, R, R, Psd, R},
        /* Failed */ {Off, R, R, R, R, R},
    };
    for (int s = 0; s < 5; s++)
        for (int e = 0; e < 6; e++)
        {
            RadioMachine link;
            bring(link, states[s], 1000);
            const uint32_t since = link.snapshot().sinceMs;
            const bool accepted = send(link, events[e], 2000);
            assert(accepted == (expected[s][e] != R));
            const Refusals &refusals = link.refusals();
            assert(refusals.count == (accepted ? 0 : 1));
            assert(accepted || (refusals.event == events[e] && refusals.state == states[s]));
            assert(link.state() == (accepted ? states[expected[s][e]] : states[s]));
            assert(link.snapshot().sinceMs == (link.state() == states[s] ? since : 2000));
            // Every change is published, and only a failure has a code.
            const RadioStatus shown = link.status();
            assert(shown.state == link.state() && !shown.receiveOnly);
            assert(shown.code == (states[s] == LinkState::Failed || (accepted && events[e] == LinkEvent::Fail) ? -2 : 0));
            assert(shown.lost == (shown.code != 0)); // Also while Off, until it receives.
        }
}

static void checkStepOrder()
{
    RadioMachine link;
    assert(link.next(missing(idle()), 0) == Step::Init);
    assert(link.next(missing(queued()), 0) == Step::Init);
    assert(link.next(disabled(missing(queued())), 0) == Step::DropFrame);
    assert(link.next(disabled(missing(idle())), 0) == Step::None);

    // A driver may be left after a rest or when new settings came in one.
    assert(link.next(idle(), 0) == Step::Init);
    assert(link.next(queued(), 0) == Step::Init);
    assert(link.next(disabled(missing(ready())), 0) == Step::None);

    link.arm(0, window);
    // The setup of a disabled radio puts its chip to sleep and removes the driver.
    assert(link.next(disabled(ready(true)), 1) == Step::Init);
    assert(link.next(disabled(ready()), 1) == Step::Init);
    assert(link.next(ready(true), 1) == Step::Receive);
    assert(link.next(ready(), 1) == Step::Receive);
    assert(link.next(queued(), 1) == Step::Transmit);
    link.checked(window - 1);
    assert(link.next(idle(), window - 1) == Step::None);
    // At the deadline a received or a queued frame comes before the setup.
    assert(link.next(idle(), window) == Step::Init);
    assert(link.next(queued(), window) == Step::Transmit);
    assert(link.next(ready(), window) == Step::Receive);
    assert(link.next(ready(true), window) == Step::Receive);
    // next() decides and never moves the machine.
    assert(link.state() == LinkState::Listening && link.snapshot().sinceMs == 0);
}

static void checkDeadlineAcrossWrap()
{
    RadioMachine link;
    link.arm(UINT32_MAX - 9, window);
    assert(link.next(idle(), UINT32_MAX) == Step::None);
    assert(link.next(idle(), window - 11) != Step::Init);
    assert(link.next(idle(), window - 10) == Step::Init);
    // Each arming restarts the window; a refused one does not.
    assert(!link.arm(window - 10, window));
    assert(link.next(idle(), window - 10) == Step::Init);
    assert(link.pause(window - 10) && link.arm(window - 10, window));
    assert(link.next(idle(), window - 10) == Step::None);
}

// The chip is asked every rxCheckMs, but only while the radio just listens.
static void checkReceiverChecks()
{
    static_assert(rxCheckMs == 5000);
    for (const uint32_t start : {1000u, UINT32_MAX - 100})
    {
        RadioMachine link;
        link.arm(start, window);
        assert(link.next(idle(), start + rxCheckMs - 1) == Step::None);
        const uint32_t due = start + rxCheckMs;
        assert(link.next(idle(), due) == Step::Check);
        assert(link.next(idle(), due + 1) == Step::Check); // Until one was made.
        assert(link.next(ready(), due) == Step::Receive);
        assert(link.next(queued(), due) == Step::Transmit);
        assert(link.next(disabled(idle()), due) == Step::Init);
        link.checked(due + 1);
        assert(link.next(idle(), due + rxCheckMs) == Step::None);
        assert(link.next(idle(), due + rxCheckMs + 1) == Step::Check);
        // It does not move the end of the listen window.
        link.checked(start + window - 1);
        assert(link.next(idle(), start + window) == Step::Init);

        RadioMachine sending;
        bring(sending, LinkState::Transmitting, start);
        sending.onAir(start, 400000); // The longest frame takes minutes.
        assert(sending.next(idle(), due) == Step::None);
        assert(sending.next(idle(), start + 399999) == Step::None);
        RadioMachine failed;
        bring(failed, LinkState::Failed, start);
        assert(failed.next(idle(), due) != Step::Check);
        RadioMachine waiting; // For a free channel.
        bringBusy(waiting, start);
        waiting.cadGate().afterScan(CadScan::Busy, start, 9000);
        // Even an oversized backoff ends before this receiver check.
        assert(waiting.next(queued(true), due) == Step::Transmit);
    }
}

static void checkOnAir()
{
    LinkFacts done = idle();
    done.txDone = true;
    for (const uint32_t start : {1000u, UINT32_MAX - 100})
    {
        RadioMachine link;
        bring(link, LinkState::Transmitting, start);
        // A transmit that the chip never started ends at once.
        assert(link.next(idle(), start) == Step::FinishTx);
        link.onAir(start + 10, 2300);
        // Nothing else happens on air, whatever else is due.
        assert(link.next(ready(true), start) == Step::None);
        assert(link.next(disabled(queued()), start + 1) == Step::None);
        assert(link.next(idle(), start + 2309) == Step::None);
        assert(link.next(idle(), start + 2310) == Step::FinishTx);
        assert(link.next(done, start) == Step::FinishTx);
        assert(link.next(disabled(done), start) == Step::FinishTx);
        assert(link.endTx(start + 5));
        assert(!link.endTx(start + 6) && link.state() == LinkState::Paused);
        assert(link.arm(start + 7, window) && link.state() == LinkState::Listening);
    }
}

static void checkCadWait()
{
    RadioMachine link;
    bringBusy(link, 1000);
    // The radio keeps listening during the backoff.
    assert(link.next(queued(true), 1199) == Step::None);
    assert(link.next(queued(true), 1200) == Step::Transmit);
    // A received frame in between does not end the wait.
    assert(link.next(ready(true), 1100) == Step::Receive);
    assert(link.pause(1100) && link.arm(1101, window) && link.cadGate().deferred(1199));
    assert(link.pause(3999) && link.cadGate().beforeScan(3999) == CadStep::Scan);
    assert(!link.cadGate().afterScan(CadScan::Busy, 3999, 740) && link.arm(3999, window));
    assert(link.next(queued(true), 3999) == Step::None);
    assert(link.next(queued(true), 4000) == Step::Transmit);
    assert(link.pause(4000) && link.cadGate().beforeScan(4000) == CadStep::GiveUp);
    assert(link.startTx(4000) && link.endTx(4100) && link.arm(4100, window));
    assert(link.state() == LinkState::Listening && link.refusals().count == 0);
}

// How long a frame to send waits for one that is being received.
static void checkRxHold()
{
    // SF12, 125 kHz, preamble 8: 40 symbols, and 255 bytes at 4/8 plus the margin.
    static_assert(rxHeaderLimitMs(12, 125.0f, 8) == 1320);
    static_assert(rxFrameLimitMs(12, 125.0f, 8) == 14553);
    bool forget = false;
    RxHold hold;
    hold.setLimits(100, 1000);
    for (const uint32_t start : {1000u, UINT32_MAX - 50})
    {
        assert(!hold.holds(Reception::None, start, forget) && !forget);
        // A preamble alone: up to the header limit, then its flag is stale.
        assert(hold.holds(Reception::Preamble, start, forget) && !forget);
        assert(hold.holds(Reception::Preamble, start + 99, forget) && !forget);
        assert(!hold.holds(Reception::Preamble, start + 100, forget) && forget);
        // The header starts the frame limit, and only once.
        assert(hold.holds(Reception::Preamble, start, forget));
        assert(hold.holds(Reception::Header, start + 90, forget));
        assert(hold.holds(Reception::Preamble, start + 500, forget));
        assert(hold.holds(Reception::Header, start + 1089, forget) && !forget);
        assert(!hold.holds(Reception::Header, start + 1090, forget) && forget);
        // The end of the reception ends the wait.
        assert(hold.holds(Reception::Header, start, forget));
        assert(!hold.holds(Reception::None, start + 10, forget) && !forget);
        assert(hold.holds(Reception::Header, start + 5000, forget) && !forget);
        hold.reset();
    }

    // So do a new receiver start and a pass without a frame to send.
    RadioMachine link;
    link.rxHold().setLimits(100, 1000);
    bring(link, LinkState::Listening, 1000);
    assert(link.rxHold().holds(Reception::Preamble, 1000, forget));
    assert(link.pause(1000) && link.arm(1050, window));
    assert(link.rxHold().holds(Reception::Preamble, 1110, forget));
    assert(link.next(idle(), 1110) == Step::None);
    assert(link.rxHold().holds(Reception::Preamble, 1300, forget));
    assert(link.next(queued(), 1350) == Step::Transmit);
    assert(!link.rxHold().holds(Reception::Preamble, 1400, forget) && forget);
}

// CAD switched off ends the wait, and so does a disabled radio.
static void checkCadCancel()
{
    RadioMachine link;
    bringBusy(link, 1000);
    assert(link.next(queued(false), 1001) == Step::Transmit);
    assert(!link.cadGate().deferred(1001));

    RadioMachine off;
    bringBusy(off, 1000);
    off.next(disabled(queued(true)), 1001);
    assert(!off.cadGate().deferred(1001));
}

// A radio without a permitted TX power does everything but transmit.
static void checkReceiveOnly()
{
    RadioMachine link;
    link.setReceiveOnly(-13);
    assert(link.next(missing(queued()), 0) == Step::Init);
    bringBusy(link, 1000);
    assert(link.next(ready(true), 1010) == Step::Receive);
    assert(link.next(idle(), 1010) == Step::None);
    assert(link.next(queued(true), 1010) == Step::DropFrame);
    assert(!link.cadGate().deferred(1010)); // The next frame gets a full wait.
    assert(link.next(queued(), 1000 + window) == Step::DropFrame);
    assert(link.next(idle(), 1000 + window) == Step::Init);
    link.setReceiveOnly(0);
    assert(link.next(queued(), 1010) == Step::Transmit);
}

// A failed radio waits for its retry. Only a radio that worked is due at once.
static void checkFailed()
{
    for (const uint32_t start : {1000u, UINT32_MAX - 100})
    {
        RadioMachine link;
        assert(link.fail(start, -2));
        assert(link.next(idle(), start) == Step::None);
        assert(link.next(queuedAt(start), start) == Step::None); // Kept for the setup.
        assert(link.next(missing(idle()), start) == Step::None);
        assert(link.next(idle(), start + retryWaitMs(0) - 1) == Step::None);
        // The setup comes first; it may still send the frame.
        assert(link.next(queuedAt(start), start + retryWaitMs(0)) == Step::Init);
        assert(link.next(idle(), start + retryWaitMs(0)) == Step::Init);
        assert(link.next(disabled(queued()), start) == Step::Init);
        assert(link.next(disabled(missing(queued())), start + retryWaitMs(0)) == Step::DropFrame);
        assert(link.close(start) && link.arm(start, window));
        assert(link.next(idle(), start + retryWaitMs(0)) != Step::Init);

        RadioMachine worked;
        bringBusy(worked, start);
        assert(worked.fail(start + 10, -705));
        assert(worked.next(queuedAt(start, true), start + 10) == Step::Init);
        assert(worked.cadGate().deferred(start + 10)); // The frame keeps its wait.
        // After a setup that fails it gets a full wait.
        assert(worked.close(start + 10) && worked.fail(start + 10, -2));
        assert(worked.next(queuedAt(start, true), start + 10) == Step::None);
        assert(!worked.cadGate().deferred(start + 10));
    }
}

// Fails its setups until only the long wait is left. The last one fails at now.
static void bringDead(RadioMachine &link, uint32_t now)
{
    for (int i = 0; i < 5; i++)
        assert(link.close(now) && link.fail(now, -2));
}

// A supply that comes back is found soon. A dead radio costs one try in 30 s.
static void checkRetryPace()
{
    for (const uint32_t start : {1000u, UINT32_MAX - 5000})
    {
        RadioMachine link;
        for (int round = 0; round < 2; round++)
        {
            uint32_t now = start;
            assert(link.arm(now, window) && link.fail(now, -707));
            assert(link.next(idle(), now) == Step::Init); // It has just worked.
            for (const uint32_t wait : {1000u, 2000u, 5000u, 10000u, 30000u, 30000u, 30000u})
            {
                assert(link.close(now) && link.fail(now, -2));
                assert(link.next(idle(), now + wait - 1) == Step::None);
                now += wait;
                assert(link.next(idle(), now) == Step::Init);
            }
            // Longer than any counter goes.
            for (int i = 0; i < 300; i++)
            {
                assert(link.close(now) && link.fail(now, -2));
                assert(link.next(idle(), now + 29999) == Step::None);
            }
            assert(link.close(now)); // The next round works first and starts anew.
        }
    }
}

// A frame is dropped when it is too old, whatever the radio does, but not on air.
static void checkFrameAge()
{
    static_assert(txAgeLimitMs == 60000);
    for (const uint32_t made : {1000u, UINT32_MAX - 30000, UINT32_MAX})
    {
        const uint32_t last = made + txAgeLimitMs;
        RadioMachine failed;
        bring(failed, LinkState::Failed, last - 100);
        assert(failed.next(queuedAt(made), last) == Step::None);
        assert(failed.next(queuedAt(made), last + 1) == Step::DropFrame);
        // Also when the setup is due.
        assert(failed.next(queuedAt(made), last - 100 + initRetryMs) == Step::DropFrame);
        // Nothing else has an age.
        assert(failed.next(idle(), last + 1) == Step::None);
        // A power that was refused is refused again.
        failed.setReceiveOnly(-13);
        assert(failed.next(queuedAt(made), made) == Step::DropFrame);
        assert(failed.next(idle(), last - 100 + initRetryMs) == Step::Init);

        RadioMachine listening;
        bring(listening, LinkState::Listening, last - 100);
        assert(listening.next(queuedAt(made), last) == Step::Transmit);
        assert(listening.next(queuedAt(made), last + 1) == Step::DropFrame);
        RadioMachine sending;
        bring(sending, LinkState::Transmitting, last);
        sending.onAir(last, 1000);
        assert(sending.next(queuedAt(made), last + 1) == Step::None);
    }
}

static void checkFailureReports()
{
    RadioMachine link;
    const uint32_t start = UINT32_MAX - 5;
    assert(link.takeFailures(start).count == 0);
    link.fail(start, -2);
    const Failures first = link.takeFailures(start);
    assert(first.count == 1 && first.code == -2);
    for (const int16_t code : {-2, -705})
    {
        link.close(start);
        link.fail(start, code);
        assert(link.takeFailures(start + reportIntervalMs - 1).count == 0);
    }
    // A refusal has a limit of its own.
    link.startTx(start);
    assert(link.takeRefusals(start).count == 1);
    const Failures second = link.takeFailures(start + reportIntervalMs);
    assert(second.count == 2 && second.code == -705);
    assert(link.takeFailures(start + 2 * reportIntervalMs).count == 0);

    // note() reports in the same way and leaves the radio as it is.
    for (const bool listening : {false, true})
    {
        RadioMachine noted;
        if (listening)
            assert(noted.arm(start, window));
        const auto before = noted.snapshot();
        noted.note(-13);
        assert(noted.state() == before.state && noted.snapshot().sinceMs == before.sinceMs);
        assert(noted.next(idle(), start) == (listening ? Step::None : Step::Init) && noted.refusals().count == 0);
        const Failures reported = noted.takeFailures(start);
        assert(reported.count == 1 && reported.code == -13);
    }
}

// A fault that repeats on every pass gives one report per minute.
static void checkRefusalReports()
{
    RadioMachine link;
    assert(link.takeRefusals(0).count == 0);
    const uint32_t start = UINT32_MAX - 100;
    link.pause(start);
    const Refusals first = link.takeRefusals(start);
    assert(first.count == 1 && first.event == LinkEvent::Pause && first.state == LinkState::Off);
    assert(link.takeRefusals(start + reportIntervalMs).count == 0);
    for (uint32_t ms = 0; ms < reportIntervalMs; ms += 10)
    {
        link.startTx(start + ms);
        assert(link.takeRefusals(start + ms).count == 0);
    }
    const Refusals second = link.takeRefusals(start + reportIntervalMs);
    assert(second.count == reportIntervalMs / 10 && second.event == LinkEvent::TxStart);
    assert(link.takeRefusals(start + reportIntervalMs).count == 0);
    for (int i = 0; i < 70000; i++)
        link.startTx(0);
    assert(link.takeRefusals(start + 2 * reportIntervalMs).count == UINT16_MAX);
}

static void checkIndependentRadios()
{
    RadioMachine first, second;
    bringBusy(first, 10);
    bring(second, LinkState::Transmitting, 20);
    assert(second.endTx(30) && second.arm(30, window));
    assert(first.cadGate().deferred(30) && first.snapshot().sinceMs == 10);
    assert(first.close(40) && second.state() == LinkState::Listening);
}

static bool shows(const RadioMachine &link, LinkState state, bool receiveOnly, int code)
{
    const RadioStatus shown = link.status();
    return shown.state == state && shown.receiveOnly == receiveOnly && shown.code == code;
}

// The code stays until a setup succeeds. Reading, log reports and errors of a
// radio that goes on do not touch it.
static void checkStatus()
{
    RadioMachine link;
    assert(shows(link, LinkState::Off, false, 0));
    link.note(-707);
    assert(shows(link, LinkState::Off, false, 0));
    assert(link.fail(0, -2));
    for (int i = 0; i < 2; i++)
        assert(shows(link, LinkState::Failed, false, -2));
    link.note(-1);
    assert(link.takeFailures(0).code == -1);
    assert(!link.fail(1, -5)); // Refused: it keeps the first code.
    assert(shows(link, LinkState::Failed, false, -2));

    // A retry shows Off with the old code while it runs, then its own result.
    assert(link.close(10) && shows(link, LinkState::Off, false, -2));
    assert(link.fail(20, INT16_MIN) && shows(link, LinkState::Failed, false, INT16_MIN));
    assert(link.close(30));
    link.setReceiveOnly(-13);
    assert(shows(link, LinkState::Off, true, INT16_MIN));
    assert(link.arm(40, window) && shows(link, LinkState::Listening, true, -13));
    assert(link.pause(50) && shows(link, LinkState::Paused, true, -13));

    // A failure explains more than the refused power, which then comes back.
    assert(link.fail(60, -16) && shows(link, LinkState::Failed, true, -16));
    assert(link.close(70) && link.arm(70, window) && shows(link, LinkState::Listening, true, -13));
    assert(link.close(80));
    link.setReceiveOnly(0);
    assert(link.arm(80, window) && shows(link, LinkState::Listening, false, 0));

    // Nothing is left to explain when the radio is switched off.
    link.setReceiveOnly(-13);
    assert(link.fail(90, -2) && link.close(90));
    link.switchedOff();
    assert(shows(link, LinkState::Off, false, 0));
}

// The poll task changes the radio while other tasks read. The three values that a
// reader gets always belong together.
static void checkConcurrentReaders()
{
    RadioMachine link;
    std::atomic<bool> done{false};
    const auto read = [&] {
        while (!done)
        {
            const RadioStatus shown = link.status();
            assert(shown.state != LinkState::Failed || shown.code == -2 || shown.code == -707);
            assert(shown.state != LinkState::Listening || shown.code == (shown.receiveOnly ? -13 : 0));
        }
    };
    std::thread first(read), second(read);
    for (uint32_t i = 0; i < 20000; i++)
    {
        assert(link.fail(i, i % 2 ? -2 : -707) && link.close(i));
        link.setReceiveOnly(i % 3 ? 0 : -13);
        assert(link.arm(i, window) && link.pause(i) && link.startTx(i) && link.endTx(i));
    }
    done = true;
    first.join();
    second.join();
}

// The question before a rest: is a frame on the air or about to be?
static void checkTxSoon()
{
    for (const uint32_t now : {5000u, UINT32_MAX - 500, 200u})
    {
        const LinkFacts frame = queuedAt(now), none = idle();
        for (const LinkState state : {LinkState::Off, LinkState::Listening, LinkState::Paused, LinkState::Transmitting})
        {
            RadioMachine link;
            bring(link, state, now);
            assert(link.txSoon(frame, now));
            // A transmit counts whatever the facts say.
            const bool onAir = state == LinkState::Transmitting;
            assert(link.txSoon(none, now) == onAir && link.txSoon(disabled(frame), now) == onAir);
            assert(link.txSoon(frame, now + txAgeLimitMs));
            assert(link.txSoon(frame, now + txAgeLimitMs + 1) == onAir);
            // A new setup, which comes first when it is Off, may give the power back.
            link.setReceiveOnly(-13);
            assert(link.txSoon(frame, now) == (onAir || state == LinkState::Off));
        }
        RadioMachine link;
        bringDead(link, now);
        const uint32_t due = now + initRetryMs;
        assert(!link.txSoon(frame, now) && !link.txSoon(frame, due - 1001));
        assert(link.txSoon(frame, due - 1000) && link.txSoon(frame, due + 5000));
        link.setReceiveOnly(-13);
        assert(!link.txSoon(frame, due));
    }
}

// Whenever a pass would send a frame, also one that sets the radio up first, the
// answer before that pass was yes.
static void checkTxSoonCoversNext()
{
    for (const LinkState state : {LinkState::Off, LinkState::Listening, LinkState::Failed})
        for (int refusal : {0, -13})
            for (const uint32_t age : {0u, 59999u, 60000u, 60001u})
                for (const bool enabled : {true, false})
                    for (uint32_t later = 0; later <= 31000; later += 500)
                    {
                        RadioMachine link;
                        const uint32_t start = 100000;
                        bring(link, state, start);
                        link.setReceiveOnly(refusal);
                        LinkFacts facts = queuedAt(start + later - age);
                        facts.enabled = enabled;
                        const bool soon = link.txSoon(facts, start + later);
                        Step step = link.next(facts, start + later);
                        if (step == Step::Init && enabled)
                        {
                            link.close(start + later);
                            link.setReceiveOnly(0);
                            link.arm(start + later, window);
                            step = link.next(facts, start + later);
                        }
                        assert(step != Step::Transmit || soon);
                    }
}

// After a rest nothing keeps a radio that failed waiting.
static void checkRetryNow()
{
    RadioMachine link;
    bringDead(link, 1000);
    assert(link.next(idle(), 2000) == Step::None);
    link.retryNow(2000);
    assert(link.next(idle(), 2000) == Step::Init);
    // The error is known until the receiver runs, also after a rest.
    assert(link.lost() && link.close(2000) && link.lost());
    assert(link.arm(2100, window) && !link.lost());
    link.retryNow(2100); // Not for one that works.
    link.checked(2100);
    assert(link.next(idle(), 2100) == Step::None);
}

int main()
{
    checkTxSoon();
    checkTxSoonCoversNext();
    checkRetryNow();
    checkStatus();
    checkConcurrentReaders();
    checkRuleMatrix();
    checkStepOrder();
    checkDeadlineAcrossWrap();
    checkReceiverChecks();
    checkOnAir();
    checkCadWait();
    checkCadCancel();
    checkRxHold();
    checkReceiveOnly();
    checkFailed();
    checkRetryPace();
    checkFrameAge();
    checkFailureReports();
    checkRefusalReports();
    checkIndependentRadios();
    puts("Radio machine passed");
}
