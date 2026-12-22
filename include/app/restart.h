#pragma once

#include <atomic>

// Raised before the application restarts, so network events ignore shutdown and no
// packet goes to a radio any more.
extern volatile bool systemRebootPending;

// No packet goes to a radio, from restRadios() to releaseRadios(). They wait in the queue.
extern std::atomic<bool> radiosHeld;

// For a cut or a restart that cannot be put off. No frame begins from here on. Waits for the
// end of one on air, but not longer than 10 s.
void restRadios();
// The radios go on. Their supply must be stable, if it was cut.
void releaseRadios();
// Central restart helper: logs the reason before calling esp_restart(), which
// is otherwise silent at the configured log level. Lets a frame on air end first and
// turns the radios off, which takes 10 s at most.
void systemRestart(const char *reason);
