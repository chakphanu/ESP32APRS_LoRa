#include <Arduino.h>
#include "packet_storage.h"
#include "aprs/history_storage.h"
#include "aprs/tx_internal.h"
#include "message.h"

extern msgType *msgQueue;

// Allocate a zeroed buffer, preferring PSRAM when the board has it so the
// internal heap stays available for the network stack and TLS. Falls back to
// internal RAM (and returns NULL only when both are exhausted).
static void *allocPreferPsram(size_t size)
{
    void *ptr = NULL;
#ifdef BOARD_HAS_PSRAM
    ptr = ps_malloc(size);
#endif
    if (ptr == NULL)
        ptr = malloc(size);
    if (ptr != NULL)
        memset(ptr, 0, size);
    return ptr;
}

void allocatePacketStorage()
{
    // IDF can register PSRAM with the heap before Arduino setup runs.
#if defined(BOARD_HAS_PSRAM) && !(CONFIG_SPIRAM_BOOT_INIT && (CONFIG_SPIRAM_USE_CAPS_ALLOC || CONFIG_SPIRAM_USE_MALLOC))
    psramAddToHeap();
#endif
    pkgList = (pkgListType *)allocPreferPsram(sizeof(pkgListType) * PKGLISTSIZE);
    Telemetry = (TelemetryType *)allocPreferPsram(sizeof(TelemetryType) * TLMLISTSIZE);
    txQueue = (txQueueType *)allocPreferPsram(sizeof(txQueueType) * PKGTXSIZE);
    msgQueue = (msgType *)allocPreferPsram(sizeof(msgType) * PKGLISTSIZE);
    if (pkgList == NULL || Telemetry == NULL || txQueue == NULL || msgQueue == NULL)
        log_e("Packet buffers allocation failed");
}
