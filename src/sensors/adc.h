#pragma once

double getTempNTC(double Vout);

namespace fw::sensor {

class Reading;
bool readAdc(const Reading &reading);

} // namespace fw::sensor
