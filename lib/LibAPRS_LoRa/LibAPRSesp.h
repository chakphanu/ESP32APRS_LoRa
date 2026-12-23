//#include <main.h>
#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdbool.h>

#include "FIFO.h"
#include "CRC-CCIT.h"
#include "HDLC.h"
#include "AX25.h"
#include "radio_settings.h"
#include "radio_status.h"
#include "../../include/radio/rx_info.h"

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

// The supply of a radio and the clock of the CPU may stop only while the radios rest.
enum class RadioRest : uint8_t {
    None,
    Hold,  // The chips go on, but nothing talks to them. For a light sleep.
    Asleep // Receiver and PA off, switch idle, chip asleep: the supply may go.
};
enum class RestAnswer : uint8_t {
    Resting,
    OnAir,     // A frame is on the air or about to be.
    Receiving, // A frame has arrived and is not read yet.
    Busy       // The radios are in use at this moment.
};
// Rests both radios or none, and never waits for a lock or a frame. Any other answer
// than Resting ends within the limits of a transmit or of the age of a packet: ask again
// later. A chip that does not answer holds Asleep up for less than 100 ms.
// Until APRS_resume() the poll does nothing and a setup only takes the settings over.
// Asleep drops the frame that waits for a radio that has failed, Hold keeps it. One that
// another task hands over at the same moment stays for the time after the rest: look at
// APRS_txUnderWay() again before the supply goes.
// began: set when the radios did not rest before this call.
RestAnswer APRS_rest(RadioRest level, bool *began = nullptr);
// The supply must be stable. The next pass of the poll sets a radio up that was asleep.
void APRS_resume();
bool APRS_radioResting(); // Any task, without a lock.
// The pins that go high when a radio has received a frame, one bit each. Only of radios that
// receive, and not in G3RUH, where noise does it too. For a light sleep, while they rest with Hold.
uint64_t APRS_wakePins();
// A radio is enabled, or not yet off. Any task, without a lock.
bool APRS_radioInUse();

// Takes the settings of radio 1 or 2 over and sets its chip up. False when the radio does not
// work with them yet, also in a rest.
bool APRS_init(uint8_t channel, const fw::radio::RadioSettings &settings);
// Without the second radio it does nothing.
void APRS_sendTNC2Pkt2(uint8_t *raw, size_t length, uint32_t queuedMs = millis());
// Defined only with the second radio: ask under if constexpr (fw::feature::rf2).
bool APRS_rf2TxBusy(void);
// A frame of radio 1 or 2 is on its way, so its settings must stay. That is not so for
// a frame that waits for the next setup of a Failed radio.
bool APRS_txUnderWay(uint8_t channel);
bool APRS_poll(void);
// Signal of the frame in hand. Only inside aprs_rf_callback: the next packet replaces it.
const rfRxInfoType &APRS_frameRxInfo();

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

void taskADDFifo(void *pvParameters);
bool APRS_checkValidCallsign(const char *callsign);
