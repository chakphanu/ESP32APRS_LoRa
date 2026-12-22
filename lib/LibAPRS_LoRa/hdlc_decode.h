#pragma once

#include <stddef.h>
#include <stdint.h>

// The output must hold len bytes and may be the same buffer as raw.
// Success returns the input byte index at the FCS and sets frame_len
// including the two FCS bytes. Failure returns len and clears frame_len.
// hdlcDecodeAX25 checks the FCS only at a closing flag or at the end of input.
// hdlcDecode (AIS) takes the first position where the FCS matches.
int hdlcDecode(uint8_t *frame_buf, size_t &frame_len, uint8_t *raw, size_t len);
int hdlcDecodeAX25(uint8_t *frame_buf, size_t &frame_len, uint8_t *raw, size_t len);
