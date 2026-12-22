#pragma once

// Raised before the application restarts, so network events ignore shutdown and no
// packet goes to a radio any more.
extern volatile bool systemRebootPending;

// Central restart helper: logs the reason before calling esp_restart(), which
// is otherwise silent at the configured log level. Lets a frame on air end first and
// turns the radios off, which takes 10 s at most.
void systemRestart(const char *reason);
