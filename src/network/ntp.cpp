#include "network/ntp.h"

#include <Arduino.h>
#include "app/task_mutex.h"
#include "config.h"
#include "config_persistence.h"

namespace fw::network {

void applyConfiguredNtp(bool useFallback)
{
    static TaskMutex mutex;
    std::lock_guard<TaskMutex> lock(mutex);

    // lwIP retains the server name pointer. Prepare the inactive buffer
    // while the current server is still using the other buffer.
    static char hosts[2][sizeof(config.ntp_host)]{};
    static bool active = false;
    const bool next = !active;
    long offset;
    {
        fw::settings::Edit edit;
        if (!edit)
            return;
        offset = 3600 * config.timeZone;
        strlcpy(hosts[next], config.ntp_host, sizeof(hosts[next]));
    }
    configTime(offset, 0, hosts[next], useFallback ? "44.63.31.199" : nullptr);
    active = next;
}

} // namespace fw::network
