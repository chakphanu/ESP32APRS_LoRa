#pragma once

#include "core.h"
#include "sensors/snapshot.h"

namespace fw::sensor {

// Only the runtime row owner can stage or publish changes. Before transferring
// that ownership, callers must release every publication lock.
void beginResetPublication();
bool resetPublicationPending();
void acceptSnapshotInputs(uint32_t version, uint16_t identity, uint16_t preserveRain,
                          bool invalidateAll, bool resetAll);
void invalidateSnapshotRows();
void recordSnapshotRead(const ReadChanges &changes);
void flushSnapshots();

} // namespace fw::sensor
