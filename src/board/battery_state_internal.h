#pragma once

namespace fw::board {

void beginBatteryMaintenance();
void publishBatteryVoltage(float voltage, int percent = -1);

} // namespace fw::board
