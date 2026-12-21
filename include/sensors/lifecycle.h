#pragma once

namespace fw::settings { class Read; }

namespace fw::sensor {

// Loop owns worker creation, deletion and power admission.
void prepareStart();
void stopped();
bool requestPark();
void cancelPark();
bool parked();
void wake();

// Owns one bounded request. Cancel on every uncommitted exit.
class ParkClaim
{
public:
    ParkClaim();
    ~ParkClaim();

    ParkClaim(const ParkClaim &) = delete;
    ParkClaim &operator=(const ParkClaim &) = delete;
    explicit operator bool() const { return acquired_; }
    void commit() { acquired_ = false; }

private:
    bool acquired_ = false;
};

// Worker calls only at a safe point, after returning all resources.
// A true result requires reinitialization before further driver work.
bool parkRequested();
bool acknowledgePark();
bool waitAtBoundary();

// Publish under the settings Edit guard, consume under settings Read.
void requestReset();
bool resetRequested();
bool takeReset(const fw::settings::Read &read, bool &reset);

} // namespace fw::sensor
