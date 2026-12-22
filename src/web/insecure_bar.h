#pragma once

#include "config.h"
#include <cstring>

namespace fw::web {

// The bar of the old pages while any station may command this device. It follows
// the mode without a reload, and nobody can close it. The new pages have their own.
constexpr char insecureBarStart[] = R"(<div id="insecure")", insecureBarRest[] = R"( style="position:sticky;top:0;z-index:99;padding:8px;background:#b00000;color:#fff;font-size:12pt;font-weight:bold">
Any station can change and restart this device by APRS message. <a href="/app#/commands" style="color:#fff">Signed commands</a></div>
<script>
(function follow() {
  fetch("/api/v1/state").then((r) => r.json()).then((now) => { document.getElementById("insecure").hidden = !now.commands_insecure; })
    .catch(() => {}).then(() => setTimeout(follow, 10000));
})();
</script>
)";

// page needs room for sizeof(insecureBarStart) + sizeof(insecureBarRest) + 7 more bytes.
inline void appendInsecureBar(char *page)
{
    strcat(page, insecureBarStart);
    if (config.message_commands != CommandMode::Insecure)
        strcat(page, " hidden");
    strcat(page, insecureBarRest);
}

} // namespace fw::web
