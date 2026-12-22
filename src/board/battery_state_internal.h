#pragma once

namespace fw::board {

void beginBatteryMaintenance(bool supported);
void publishBatteryVoltage(float voltage);

} // namespace fw::board
