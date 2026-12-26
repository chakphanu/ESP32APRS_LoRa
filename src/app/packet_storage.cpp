#include <Arduino.h>
#include <new>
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

// Construct the rows in their final storage, including any member defaults.
// Prefer PSRAM so the network stack and TLS can use the internal heap.
template <typename Row, size_t Count>
static Row *allocPreferPsram()
{
    constexpr size_t size = sizeof(Row) * Count;
    void *ptr = NULL;
    if (fw::feature::psram)
        ptr = ps_malloc(size);
    if (ptr == NULL)
        ptr = malloc(size);
    return ptr ? ::new (ptr) Row[Count]{} : nullptr;
}

void allocatePacketStorage()
{
    addPsramToHeap();
    pkgList = allocPreferPsram<pkgListType, PKGLISTSIZE>();
    Telemetry = allocPreferPsram<TelemetryType, TLMLISTSIZE>();
    txQueue = allocPreferPsram<txQueueType, PKGTXSIZE>();
    msgQueue = allocPreferPsram<msgType, PKGLISTSIZE>();
    heardSignals = allocPreferPsram<fw::aprs::HeardSignal, SIGNALLISTSIZE>();
    fw::memory::noteBlock("Packet history", pkgList, sizeof(pkgListType) * PKGLISTSIZE);
    fw::memory::noteBlock("Telemetry", Telemetry, sizeof(TelemetryType) * TLMLISTSIZE);
    fw::memory::noteBlock("Send queue", txQueue, sizeof(txQueueType) * PKGTXSIZE);
    fw::memory::noteBlock("Messages", msgQueue, sizeof(msgType) * PKGLISTSIZE);
    fw::memory::noteBlock("Heard signals", heardSignals, sizeof(fw::aprs::HeardSignal) * SIGNALLISTSIZE);
    if (pkgList == NULL || Telemetry == NULL || txQueue == NULL || msgQueue == NULL || heardSignals == NULL)
        log_e("Packet buffers allocation failed");
}
