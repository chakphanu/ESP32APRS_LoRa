// The whole LibAPRS.cpp, with a check of its state machines.
#include "LibAPRS.cpp"

// Holds after every poll pass. A machine that disagrees with the driver or
// refused an event has lost track of the radio.
void checkLinks()
{
#ifdef RF2
    using fw::radio::LinkState;
    const LinkState rf2 = rf2Link.state();
    assert(rf2Link.rejected() == 0);
    assert(rf2 != LinkState::Paused);
    assert((rf2 == LinkState::Off) == (radioHal1 == nullptr));
    assert((rf2 == LinkState::Transmitting) == rf2TxActive);
    if (rf2 == LinkState::Listening || rf2 == LinkState::Waiting)
        assert(!rxState1.disabled());
#endif
}
