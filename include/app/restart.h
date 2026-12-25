#pragma once

#include <atomic>
#include <cstdint>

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

// Why the device started. The reason of a planned restart is kept over it, see
// board/retained.cpp; the chip itself only knows that software did it.
struct RestartNote
{
    uint32_t check; // Fits the text, which is noise after a power cut.
    char reason[44];
};
extern RestartNote restartNote;
// For a restart that cannot use systemRestart().
void noteRestart(const char *reason);
// Once in setup(), before the first use of startCause().
void readStartCause();
const char *startCause(); // For people, such as "user request (web)" or "crash".
bool startAfterFault();   // A crash, a hang, a voltage drop or nobody knows.
