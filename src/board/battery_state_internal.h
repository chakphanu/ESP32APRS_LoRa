#pragma once

namespace fw::board {

void beginBatteryMaintenance();
void publishBatteryVoltage(float voltage);

} // namespace fw::board
