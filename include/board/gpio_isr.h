#pragma once

namespace fw::board
{
// Setup only, before the tasks start. The core that attaches the first GPIO
// interrupt serves all of them: this makes it the given core. Not for a board
// that has attached one already.
void installGpioIsrService(int core);
}
