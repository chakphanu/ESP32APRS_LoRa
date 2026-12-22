#pragma once

// Raised before the application restarts, so network events ignore shutdown and no
// packet goes to a radio any more.
extern volatile bool systemRebootPending;

// For a cut or a restart that cannot be put off. Waits for the end of a frame, but not
// longer than 10 s. The radios rest until APRS_resume().
void restRadios();
// Central restart helper: logs the reason before calling esp_restart(), which
// is otherwise silent at the configured log level. Lets a frame on air end first and
// turns the radios off, which takes 10 s at most.
void systemRestart(const char *reason);
