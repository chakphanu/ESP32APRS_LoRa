#pragma once

namespace fw::board {

void beginBatteryMaintenance(bool supported);
void publishMaintenanceVoltage(float voltage);

} // namespace fw::board
