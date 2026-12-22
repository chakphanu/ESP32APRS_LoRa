#include "RadioHooks.h"
#include "app/statistics.h"

void radioNoteTxQueued(bool queued)
{
    if (queued)
        status.txCount++;
    else
        status.dropCount++;
}
