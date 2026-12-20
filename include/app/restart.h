#pragma once

// Raised before the application restarts, so network events ignore shutdown.
extern volatile bool systemRebootPending;

// Central restart helper: logs the reason before calling esp_restart(), which
// is otherwise silent at the configured log level.
void systemRestart(const char *reason);
