#include "RadioMachine.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace fw::radio;

// The rules LibAPRS uses for the two radios.
static constexpr LinkRules rf1{true, true, false};
static constexpr LinkRules rf2{false, false, true};
static constexpr uint32_t window = 60000;

static LinkFacts idle()
{
    return {true, true, false, false, false, false};
}

static LinkFacts queued(bool useCad = false)
{
    LinkFacts facts = idle();
    facts.txQueued = true;
    facts.useCad = useCad;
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
    assert(link.arm(now, window));
    if (state == LinkState::Listening)
        return;
    assert(link.pause(now));
    if (state == LinkState::Waiting)
    {
        assert(link.cadGate().beforeScan(now) == CadStep::Scan);
        assert(!link.cadGate().afterScan(CadScan::Busy, now, 200));
        assert(link.arm(now, window));
    }
    else if (state == LinkState::Transmitting)
    {
        assert(link.startTx(now));
    }
    assert(link.state() == state && link.refusals().count == 0);
}

static bool send(RadioMachine &link, LinkEvent event, uint32_t now)
{
    switch (event)
    {
    case LinkEvent::Close: return link.close(now);
    case LinkEvent::Arm: return link.arm(now, window);
    case LinkEvent::Pause: return link.pause(now);
    case LinkEvent::TxStart: return link.startTx(now);
    case LinkEvent::TxEnd: return link.endTx(LinkReason::TxDone, now);
    }
    return false;
}

// Every event in every state. A refused event changes nothing but the count.
static void checkRuleMatrix()
{
    constexpr LinkState states[] = {LinkState::Off, LinkState::Listening, LinkState::Waiting,
                                    LinkState::Paused, LinkState::Transmitting};
    constexpr LinkEvent events[] = {LinkEvent::Close, LinkEvent::Arm, LinkEvent::Pause,
                                    LinkEvent::TxStart, LinkEvent::TxEnd};
    constexpr int R = -1, Off = 0, Lst = 1, Psd = 3, Air = 4;
    constexpr int expected[5][5] = {
        //            Close Arm  Pause Start End
        /* Off */    {Off, Lst, R, R, R},
        /* Listen */ {Off, R, Psd, R, R},
        /* Wait */   {Off, R, Psd, R, R},
        /* Paused */ {Off, Lst, R, Air, R},
        /* On air */ {Off, R, R, R, Psd},
    };
    for (const LinkRules rules : {rf1, rf2})
        for (int s = 0; s < 5; s++)
            for (int e = 0; e < 5; e++)
            {
                RadioMachine link(rules);
                bring(link, states[s], 1000);
                const uint32_t since = link.snapshot().sinceMs;
                const bool accepted = send(link, events[e], 2000);
                assert(accepted == (expected[s][e] != R));
                const Refusals &refusals = link.refusals();
                assert(refusals.count == (accepted ? 0 : 1));
                assert(accepted || (refusals.event == events[e] && refusals.state == states[s]));
                assert(link.state() == (accepted ? states[expected[s][e]] : states[s]));
                assert(link.snapshot().sinceMs == (link.state() == states[s] ? since : 2000));
            }
}

static void checkStepOrder()
{
    for (const LinkRules rules : {rf1, rf2})
    {
        RadioMachine link(rules);
        assert(link.next(missing(idle()), 0) == Step::Init);
        assert(link.next(missing(queued()), 0) == Step::Init);
        const Step whenOff = rules.dropWhenOff ? Step::DropFrame : Step::None;
        assert(link.next(disabled(missing(queued())), 0) == whenOff);

        link.arm(0, window);
        assert(link.next(disabled(ready(true)), 1) == whenOff);
        assert(link.next(ready(true), 1) == Step::Receive);
        assert(link.next(ready(), 1) == Step::Receive);
        assert(link.next(queued(), 1) == Step::Transmit);
        assert(link.next(idle(), window - 1) == Step::None);
        // At the deadline only a queued frame prevents a new setup of RF1.
        const Step expired = rules.watchdog ? Step::Init : Step::None;
        assert(link.next(idle(), window) == expired);
        assert(link.next(queued(), window) == Step::Transmit);
        assert(link.next(ready(), window) == (rules.watchdog ? Step::Init : Step::Receive));
        assert(link.next(ready(true), window) == Step::Receive);
        // next() decides and never moves the machine.
        assert(link.state() == LinkState::Listening && link.snapshot().sinceMs == 0);
    }
}

static void checkDeadlineAcrossWrap()
{
    RadioMachine link(rf1);
    link.arm(UINT32_MAX - 9, window);
    assert(link.next(idle(), UINT32_MAX) == Step::None);
    assert(link.next(idle(), window - 11) == Step::None);
    assert(link.next(idle(), window - 10) == Step::Init);
    // Each arming restarts the window; a refused one does not.
    assert(!link.arm(window - 10, window));
    assert(link.next(idle(), window - 10) == Step::Init);
    assert(link.pause(window - 10) && link.arm(window - 10, window));
    assert(link.next(idle(), window - 10) == Step::None);
}

static void checkOnAir()
{
    LinkFacts done = idle();
    done.txDone = true;
    for (const uint32_t start : {1000u, UINT32_MAX - 100})
    {
        RadioMachine link(rf2);
        bring(link, LinkState::Transmitting, start);
        // Nothing else happens on air, whatever else is due.
        assert(link.next(ready(true), start) == Step::None);
        assert(link.next(disabled(queued()), start + 1) == Step::None);
        assert(link.next(idle(), start + rf2TxTimeoutMs) == Step::None);
        assert(link.next(idle(), start + rf2TxTimeoutMs + 1) == Step::FinishTx);
        assert(link.next(done, start) == Step::FinishTx);
        assert(link.next(disabled(done), start) == Step::FinishTx);
        assert(link.endTx(LinkReason::TxTimeout, start + 5));
        assert(link.snapshot().reason == LinkReason::TxTimeout);
        assert(!link.endTx(LinkReason::TxDone, start + 6) && link.state() == LinkState::Paused);
        assert(link.arm(start + 7, window) && link.state() == LinkState::Listening);
    }
}

static void checkCadWait()
{
    for (const LinkRules rules : {rf1, rf2})
    {
        RadioMachine link(rules);
        bring(link, LinkState::Waiting, 1000);
        // During the backoff RF1 pauses on every pass, RF2 keeps listening.
        assert(link.next(queued(true), 1199) == (rules.scanEveryPass ? Step::Transmit : Step::None));
        assert(link.next(queued(true), 1200) == Step::Transmit);
        // A received frame in between does not end the wait.
        assert(link.next(ready(true), 1100) == Step::Receive);
        assert(link.pause(1100) && link.arm(1101, window) && link.state() == LinkState::Waiting);
        assert(link.pause(3999) && link.cadGate().beforeScan(3999) == CadStep::Scan);
        assert(!link.cadGate().afterScan(CadScan::Busy, 3999, 1) && link.arm(3999, window));
        assert(link.pause(4000) && link.cadGate().beforeScan(4000) == CadStep::GiveUp);
        assert(link.startTx(4000) && link.endTx(LinkReason::TxDone, 4100) && link.arm(4100, window));
        assert(link.state() == LinkState::Listening && link.refusals().count == 0);
    }
}

// CAD switched off ends the wait on both radios, a disable only on RF2.
static void checkCadCancel()
{
    for (const LinkRules rules : {rf1, rf2})
    {
        RadioMachine link(rules);
        bring(link, LinkState::Waiting, 1000);
        assert(link.next(queued(false), 1001) == Step::Transmit);
        assert(link.pause(1001) && link.arm(1001, window) && link.state() == LinkState::Listening);

        RadioMachine off(rules);
        bring(off, LinkState::Waiting, 1000);
        off.next(disabled(queued(true)), 1001);
        assert(off.pause(1001) && off.arm(1001, window));
        assert(off.state() == (rules.dropWhenOff ? LinkState::Listening : LinkState::Waiting));
    }
}

// A fault that repeats on every pass gives one report per minute.
static void checkRefusalReports()
{
    RadioMachine link(rf1);
    assert(link.takeRefusals(0).count == 0);
    const uint32_t start = UINT32_MAX - 100;
    link.pause(start);
    const Refusals first = link.takeRefusals(start);
    assert(first.count == 1 && first.event == LinkEvent::Pause && first.state == LinkState::Off);
    assert(link.takeRefusals(start + refusalReportMs).count == 0);
    for (uint32_t ms = 0; ms < refusalReportMs; ms += 10)
    {
        link.startTx(start + ms);
        assert(link.takeRefusals(start + ms).count == 0);
    }
    const Refusals second = link.takeRefusals(start + refusalReportMs);
    assert(second.count == refusalReportMs / 10 && second.event == LinkEvent::TxStart);
    assert(link.takeRefusals(start + refusalReportMs).count == 0);
    for (int i = 0; i < 70000; i++)
        link.startTx(0);
    assert(link.takeRefusals(start + 2 * refusalReportMs).count == UINT16_MAX);
}

static void checkIndependentRadios()
{
    RadioMachine first(rf1), second(rf2);
    bring(first, LinkState::Waiting, 10);
    bring(second, LinkState::Transmitting, 20);
    assert(second.endTx(LinkReason::TxDone, 30) && second.arm(30, window));
    assert(first.state() == LinkState::Waiting && first.snapshot().sinceMs == 10);
    assert(first.close(40) && second.state() == LinkState::Listening);
}

int main()
{
    checkRuleMatrix();
    checkStepOrder();
    checkDeadlineAcrossWrap();
    checkOnAir();
    checkCadWait();
    checkCadCancel();
    checkRefusalReports();
    checkIndependentRadios();
    puts("Radio machine passed");
}
