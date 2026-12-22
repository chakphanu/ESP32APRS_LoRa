//#include <main.h>
#ifndef LIBAPRSESP_H
#define LIBAPRSESP_H

#include <Arduino.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdbool.h>

#include "FIFO.h"
#include "CRC-CCIT.h"
#include "HDLC.h"
#include "AX25.h"
#include "RadioStatus.hpp"

#include "../../include/config.h"

// Hold this lock from the first web config write through driver setup.
class RadioLock {
    SemaphoreHandle_t held;
public:
    explicit RadioLock(SemaphoreHandle_t mutex, TickType_t wait = portMAX_DELAY)
        : held(xSemaphoreTakeRecursive(mutex, wait) == pdTRUE ? mutex : nullptr) {}
    RadioLock(const RadioLock &) = delete;
    RadioLock &operator=(const RadioLock &) = delete;
    ~RadioLock() { unlock(); }
    explicit operator bool() const { return held != nullptr; }
    void unlock() {
        if (held) {
            xSemaphoreGiveRecursive(held);
            held = nullptr;
        }
    }
};

RadioLock APRS_tryRadioConfig();

// Try to exclude radio transactions during a power or clock restoration.
// Pending frames do not prevent restoration. Release before settling rails.
class RadioRestoreGuard
{
public:
    RadioRestoreGuard();
    ~RadioRestoreGuard();
    RadioRestoreGuard(const RadioRestoreGuard &) = delete;
    RadioRestoreGuard &operator=(const RadioRestoreGuard &) = delete;
    explicit operator bool() const { return locked_; }

private:
    bool locked_ = false;
};

bool APRS_init(Configuration *cfg);
#ifdef RF2
bool APRS_init2(Configuration *cfg);
void APRS_sendTNC2Pkt2(uint8_t *raw, size_t length, uint32_t queuedMs = millis());
bool APRS_rf2TxBusy(void);
#endif
// A frame of radio 1 or 2 is on its way, so its settings must stay. That is not so for
// a frame that waits for the next setup of a Failed radio.
bool APRS_txUnderWay(uint8_t channel);
bool APRS_poll(void);

// void APRS_setCallsign(char *call, int ssid);
// void APRS_setDestination(char *call, int ssid);
// void APRS_setMessageDestination(char *call, int ssid);
// void APRS_setPath1(char *call, int ssid);
// void APRS_setPath2(char *call, int ssid);

// void APRS_setPreamble(unsigned long pre);
// void APRS_setTail(unsigned long tail);
// void APRS_useAlternateSymbolTable(bool use);
// void APRS_setSymbol(char sym);

// void APRS_setLat(char *lat);
// void APRS_setLon(char *lon);
// void APRS_setPower(int s);
// void APRS_setHeight(int s);
// void APRS_setGain(int s);
// void APRS_setDirectivity(int s);

// void APRS_sendPkt(void *_buffer, size_t length);
// void APRS_sendLoc(void *_buffer, size_t length);
// void APRS_sendMsg(void *_buffer, size_t length);
// void APRS_msgRetry();

//void APRS_printSettings();
// queuedMs: when the packet was made. A radio that fails keeps the frame until it is
// txAgeLimitMs old.
void APRS_sendTNC2Pkt(uint8_t *raw, size_t length, uint32_t queuedMs = millis());

//void APRS_setFreq(float freq);

// void base91encode(long ltemp,char *s);
// long semicircles(char *degstr, char hemi);

int APRS_getTNC2Pkt(uint8_t *raw,String info);

int freeMemory();
void radioSleep();

void taskADDFifo(void *pvParameters);
bool APRS_checkValidCallsign(const char *callsign);

#endif
