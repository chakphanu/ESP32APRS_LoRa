// The files that drive the radios as one unit, so the tests reach their
// statics, with a check of the state machines. Keep in step with sources.sh.
#include "LibAPRS.cpp"
#include "radio_receive.cpp"
#include "radio_rf1.cpp"
#ifdef RF2
#include "radio_rf2.cpp"
#endif
#include "radio_init.cpp"

// A radio that fails is logged, which every other case treats as an error.
bool failuresExpected = false;

// Holds after every poll pass. A machine that disagrees with the driver or
// refused an event has lost track of the radio.
void checkLinks()
{
    using fw::radio::LinkState;
    const LinkState rf1 = rf1Link.state();
    assert((failuresExpected || errorLogs == 0) && rf1Link.refusals().count == 0);
    // New settings in a rest leave the old driver to the setup after it.
    if (APRS_radioResting())
        return;
    // The RF1 transmit blocks, so it never outlasts a pass.
    assert(rf1 != LinkState::Paused && rf1 != LinkState::Transmitting);
    assert((rf1 == LinkState::Off) == (radioHal == nullptr));
    assert(rf1 != LinkState::Failed || (failuresExpected && rxState.disabled()));
#ifdef RF2
    const LinkState rf2 = rf2Link.state();
    assert(rf2Link.refusals().count == 0);
    assert(rf2 != LinkState::Paused);
    assert((rf2 == LinkState::Off) == (radioHal1 == nullptr));
    assert(rf2 != LinkState::Failed || (failuresExpected && rxState1.disabled()));
    assert((rf2 == LinkState::Transmitting) == rf2TxActive);
    if (rf2 == LinkState::Listening)
        assert(!rxState1.disabled());
#endif
}
