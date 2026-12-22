#pragma once

namespace fw {

// A firmware update takes minutes, and a restart in the middle breaks it. New
// settings on trial end with a restart, also by a timer. So only one of the two
// can run. Each side first takes its place and then looks at the other one.
enum class UpdateStart { Ok, Busy, OnTrial };
// Call endUpdate() if the update fails. Any task may call these.
UpdateStart beginUpdate();
void endUpdate();
bool updateRuns();
// The reason for a refused update, for the user.
const char *reasonOf(UpdateStart refused);

} // namespace fw
