#pragma once

namespace fw::board {

// The loop controls the supply of the display and all recovery decisions. After every cut
// that feeds the panel, see displaySupply(): it has to be set up again.
void noteDisplayPowerOff();
// After a cut of the rails of the PMU.
void noteDisplayRailOff();

// While admission is closed, check the PMU bus first. Check all remaining
// controllers only once peripheral power is back and the rails have settled.
void verifyI2cAfterWake();
void verifyI2cAfterSettle();

// Called after the rails have settled and device admission is open.
void restoreI2cDevices();

// Service pending recovery on the existing ten-second maintenance tick.
void serviceI2cRecovery();

} // namespace fw::board
