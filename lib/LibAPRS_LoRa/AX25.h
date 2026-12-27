#pragma once

#include <Arduino.h>
#include <atomic>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "FIFO.h"
#include "hdlc_decode.h"

#define AX25_MIN_FRAME_LEN 18
#define AX25_MAX_INFO_LEN 256

#define AX25_MAX_FRAME_LEN 330

#define AX25_CRC_CORRECT  0xF0B8

#define AX25_CTRL_UI      0x03
#define AX25_PID_NOLAYER3 0xF0

struct AX25Ctx;     // Forward declarations
struct AX25Msg;

extern std::atomic<bool> ax25_stateTx;
extern int transmissionState;

// A validated UI body without FCS. Only valid during the decoder callback.
struct AX25FrameView
{
    const uint8_t *data;
    size_t length;
    uint8_t rptCount;
};

static_assert(AX25_MAX_FRAME_LEN <= UINT16_MAX, "AX.25 body length must fit");

// Owned, byte-copyable queue storage. Preserve SSID bits and binary payload.
struct AX25Body
{
    uint16_t length;
    uint8_t rptCount;
    uint8_t data[AX25_MAX_FRAME_LEN];

    void assign(const AX25FrameView &frame)
    {
        length = frame.length;
        rptCount = frame.rptCount;
        memcpy(data, frame.data, length);
    }
};

typedef void (*ax25_callback_t)(const AX25FrameView &frame);

typedef struct AX25Ctx {
    uint8_t buf[AX25_MAX_FRAME_LEN];
    FILE *ch;
    size_t frame_len;
    uint16_t crc_in;
    uint16_t crc_out;
    ax25_callback_t hook;
    bool sync;
    bool escape;
} AX25Ctx;

typedef struct ax25header_struct{   
    char addr[7];
    uint8_t ssid; 
    bool ssidChar;  
}ax25header;

typedef struct ax25frame_struct{   
    ax25header  header[10];
    char data[AX25_MAX_INFO_LEN + 1];
    bool truncated;
}ax25frame;

#define AX25_CALL(str, id) {.call = (str), .ssid = (id) }
#define AX25_MAX_RPT 8
#define AX25_REPEATED(msg, n) ((msg)->rpt_flags & BV(n))

#define CALL_OVERSPACE 1

typedef struct AX25Call {
    char call[6+CALL_OVERSPACE];
    //char STRING_TERMINATION = 0;
    uint8_t ssid;
} AX25Call;

typedef struct AX25Msg {
    AX25Call src;
    AX25Call dst;
    AX25Call rpt_list[AX25_MAX_RPT];
    uint8_t  rpt_count;
    uint8_t  rpt_flags;
    uint16_t ctrl;
    uint8_t  pid;
    uint8_t info[AX25_MAX_INFO_LEN + 1]; // Local text terminator, never part of the wire length.
    size_t len;
} AX25Msg;

typedef struct Hdlc
{
    uint8_t demodulatedBits;
    uint8_t bitIndex;
    uint8_t currentByte;
    bool receiving;
} Hdlc;

void ax25_sendVia(AX25Ctx *ctx, const AX25Call *path, size_t path_len, const void *_buf, size_t len);
#define ax25_send(ctx, dst, src, buf, len) ax25_sendVia(ctx, ({static AX25Call __path[]={dst, src}; __path;}), 2, buf, len)

void rx_Fifo_flush(void);
void tx_putchar(char c);
int tx_getchar(void);
void tx_rewind(void); // Reads the frame of the last ax25_sendBuf() again.
void rx_putchar(char c);
int rx_getchar(void);
void ax25_poll(AX25Ctx *ctx);
void ax25_sendRaw(AX25Ctx *ctx, void *_buf, size_t len);
// Packet inputs own their bytes. Only the stream initializer flushes the RX FIFO.
void ax25_reset_context(AX25Ctx *ctx, ax25_callback_t hook);
void ax25_init(AX25Ctx *ctx, ax25_callback_t hook);
char ax25_encode(ax25frame &frame, const char *raw, int size);
bool ax25_build_frame(AX25Ctx &ctx, const ax25frame &frame);
// Return a complete stuffed frame length, or zero. Discard output on failure.
size_t ax25_encode_tnc2(uint8_t *out, size_t capacity, const char *raw, size_t length);
void ax25_decode(AX25Ctx *ctx);
// Limit the information field when the caller requires a lossless AX25Msg.
// Raw RF consumers can still keep the entire validated body.
void ax25_decode_body(const uint8_t *data, size_t length, ax25_callback_t hook,
                      size_t maxInfoLength = AX25_MAX_FRAME_LEN);
// Synchronous only: the decoded message owns its contents on return.
void ax25_unpack(AX25Msg &msg, const AX25FrameView &frame);
void ax25_unpack(AX25Msg &msg, const AX25Body &body);
//void ax25sendFrame(AX25Ctx *ctx,ax25frame *pkg);
int hdlcFrame(uint8_t *outbuf, size_t outbuf_len, AX25Ctx *ctx, ax25frame *pkg);
uint8_t *ax25_putRaw(uint8_t *raw,AX25Ctx *ctx, uint8_t c);
void ax25_sendBuf(uint8_t *_buf, size_t len);
bool hdlcParse(Hdlc *hdlc, bool bit, FIFOBuffer *fifo);
bool isValidToken(const char *s, bool allowEmpty = true);
unsigned int strpos(char *txt, char chk);