#pragma once

#include <stddef.h>
#include <stdint.h>

// The output must hold len bytes and may be the same buffer as raw.
// Success returns the input byte index at the FCS and sets frame_len
// including the two FCS bytes. Failure returns len and clears frame_len.
// The FCS is checked only at a closing flag or at the end of input. AIS frames
// use the same HDLC framing as AX.25 and go through the same function.
int hdlcDecodeAX25(uint8_t *frame_buf, size_t &frame_len, uint8_t *raw, size_t len);
