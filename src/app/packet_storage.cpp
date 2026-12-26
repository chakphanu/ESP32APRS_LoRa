#include <Arduino.h>
#include "app/memory_ledger.h"
#include "core/features.h"
#include "packet_storage.h"
#include "aprs/history_storage.h"
#include "aprs/tx_internal.h"
#include "message.h"

extern msgType *msgQueue;

// IDF can register PSRAM with the heap before Arduino setup runs.
#if defined(BOARD_HAS_PSRAM) && !(CONFIG_SPIRAM_BOOT_INIT && (CONFIG_SPIRAM_USE_CAPS_ALLOC || CONFIG_SPIRAM_USE_MALLOC))
static void addPsramToHeap() { psramAddToHeap(); }
#else
static void addPsramToHeap() {}
#endif

// Allocate a zeroed buffer, preferring PSRAM when the board has it so the
// internal heap stays available for the network stack and TLS. Falls back to
// internal RAM (and returns NULL only when both are exhausted).
static void *allocPreferPsram(size_t size)
{
    void *ptr = NULL;
    if (fw::feature::psram)
        ptr = ps_malloc(size);
    if (ptr == NULL)
        ptr = malloc(size);
    if (ptr != NULL)
        memset(ptr, 0, size);
    return ptr;
}

void allocatePacketStorage()
{
    addPsramToHeap();
    pkgList = (pkgListType *)allocPreferPsram(sizeof(pkgListType) * PKGLISTSIZE);
    Telemetry = (TelemetryType *)allocPreferPsram(sizeof(TelemetryType) * TLMLISTSIZE);
    txQueue = (txQueueType *)allocPreferPsram(sizeof(txQueueType) * PKGTXSIZE);
    msgQueue = (msgType *)allocPreferPsram(sizeof(msgType) * PKGLISTSIZE);
    heardSignals = (fw::aprs::HeardSignal *)allocPreferPsram(sizeof(fw::aprs::HeardSignal) * SIGNALLISTSIZE);
    fw::memory::noteBlock("Packet history", pkgList, sizeof(pkgListType) * PKGLISTSIZE);
    fw::memory::noteBlock("Telemetry", Telemetry, sizeof(TelemetryType) * TLMLISTSIZE);
    fw::memory::noteBlock("Send queue", txQueue, sizeof(txQueueType) * PKGTXSIZE);
    fw::memory::noteBlock("Messages", msgQueue, sizeof(msgType) * PKGLISTSIZE);
    fw::memory::noteBlock("Heard signals", heardSignals, sizeof(fw::aprs::HeardSignal) * SIGNALLISTSIZE);
    if (pkgList == NULL || Telemetry == NULL || txQueue == NULL || msgQueue == NULL || heardSignals == NULL)
        log_e("Packet buffers allocation failed");
}
