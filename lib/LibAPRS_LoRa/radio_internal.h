#pragma once

#include <RadioLib.h>
#include <Arduino.h>
#include "AX25.h"
#include "LibAPRSesp.h"
#include "radio_slot.h"
#include "radio_rx.h"
#include "radio_payload.h"
#include "radio_policy.h"
#include "radio_machine.h"
#include "radio_settings.h"
#include "../../include/core/features.h"
#include "../../include/radio/rx_info.h"
#include "radio_hooks.h"

// Shared by the files that drive the radios. Nothing outside this library
// includes it. Unless noted, callers hold radioMutex.

constexpr int MAX_RFBUFF = fw::radio::packetCapacity;

// Encoded G3RUH flags. RadioLib takes a mutable sync word.
struct G3ruhTxSync
{
    uint8_t bytes[8] = {0xf5, 0xd4, 0xd9, 0x59, 0x07, 0xc2, 0x01, 0x3f};
};

// The state and callbacks of one radio. Setup and the receive path are shared
// and reach either radio only through this.
struct RadioPort
{
    uint8_t channel;
    RadioSlot &slot;
    IRadioHal *&hal;
    RadioRx &rx;
    fw::radio::RadioMachine &link;
    const fw::radio::RadioSettings &settings;
    uint8_t *fifoBuff;
    const int &fifoLen;
    const float &fifoRssi;
    TaskHandle_t &fifoTask;
    void (*fifoWorker)(void *);
    const char *fifoTaskName;
    void (*onPacket)();
    void (*onFifo)();
    void (*onFifoTxDone)(); // RF2 only: TX done arrives on DIO0 in FIFO mode
    void (*stop)(); // Ends interrupts before the driver is replaced.
    void (*rearm)();
    rfRxInfoType (*status)();
    float sx126xCurrentLimit;
    // What the code for all radios does with this one.
    const std::atomic<fw::radio::FrameFormat> &format; // Of the captured settings.
    void (*capture)(const fw::radio::RadioSettings &settings); // Also needs fifoMutex.
    bool (*poll)();
    RestAnswer (*mayRest)(bool &frameWaits); // Both locks are held.
    void (*dropFrame)();
    void (*finishRetry)(); // Late TX_DONE: retire only the frame saved for retry.
    // Set while a transmit goes on after the pass that started it, while radioMutex
    // is free. Null on RF1, whose transmit ends within the pass.
    const std::atomic<bool> *txActive;
};

extern SPIClass spi;
extern AX25Ctx AX25;
extern rfRxInfoType pollRx;

// LibAPRS.cpp. Take radioMutex before fifoMutex. The slots stay next to the
// locks because their constructors must keep their order.
extern const SemaphoreHandle_t radioMutex;
extern const SemaphoreHandle_t fifoMutex;
extern RadioSlot radioSlot;
extern std::atomic<RadioRest> restLevel; // Written with both locks held.
bool cadChannelReady(IRadioHal *hal, fw::radio::CadGate &gate);
uint32_t txLimitMs(const fw::radio::RadioSettings &s, size_t length); // Of the frame on air.

// radio_receive.cpp
extern fw::radio::PollWorkspace pollWork;
rfRxInfoType readSignal(IRadioHal *hal, uint8_t channel, uint8_t type,
                        uint8_t mode, float gainDb, bool boost, float bandwidth);
int deliverTnc2(const char *text, size_t length);
bool receive(const RadioPort &port);
// Turns the receiver off for a transmit. False when a frame is waiting or being
// read: keep the queued frame and let the next pass try again.
bool claimReceiver(const RadioPort &port);
// True while a LoRa frame is being received: start no CAD and no transmit, and
// leave the receiver as it is.
bool frameArriving(const RadioPort &port);
// True while the setup of a passed listen window has to wait for a frame.
bool setupWaits(const RadioPort &port);
// False when the chip shows twice that it does not receive, as after a break of its
// supply. The radio is then Failed and due for a setup at once.
bool receiverRuns(const RadioPort &port);

// The codes that count only when they come twice, because a chip that works can
// give them once:
// - SPI_WRITE_FAILED: RadioLib reads an SX127x register back and stops after 2 to
//   5 ms by the clock. The task may have been paused in that time.
// - SPI_CMD_*: an SX126x or SX128x shows the status of the command before.
// - CHIP_NOT_FOUND: a status of 0x00 or 0xFF. A begin() that did not find the chip
//   gives it too, after a search of up to 10 s: see initRadio().
inline bool mayPass(int16_t code)
{
    return code == RADIOLIB_ERR_SPI_WRITE_FAILED || code == RADIOLIB_ERR_SPI_CMD_TIMEOUT ||
           code == RADIOLIB_ERR_SPI_CMD_INVALID || code == RADIOLIB_ERR_SPI_CMD_FAILED ||
           code == RADIOLIB_ERR_CHIP_NOT_FOUND;
}

// Takes a code that confirmed() has seen twice: the chip is not there or does not
// obey. The others, such as UNKNOWN and WRONG_MODEM, are only reported.
inline bool chipLost(int16_t code) { return mayPass(code); }

// The call must be repeatable.
template <typename Call>
int16_t confirmed(Call call)
{
    const int16_t code = call();
    return mayPass(code) ? call() : code;
}

// radio_init.cpp
// Takes the RadioLib code of a receiver start or its restore. False when the chip is
// lost: the radio is then Failed and its receiver must be off. Any other error
// is only reported and the radio goes on.
bool chipUsable(const RadioPort &port, int16_t code);
// PA off, switch idle, chip asleep, driver removed. Not for a radio on air. Also needs
// fifoMutex.
void putToSleep(const RadioPort &port);
// Set a radio up with the captured settings. Refused while its transmit is under way.
bool setUp(const RadioPort &port);

// Of one radio that is not resting. Both locks are held.
RestAnswer mayRest(const RadioPort &port, const fw::radio::LinkFacts &facts);

// radio_rf1.cpp
extern TaskHandle_t fifoTaskHandle;
extern const RadioPort rf1Port;
extern std::atomic<fw::radio::FrameFormat> rf1Format; // Of the captured settings.
extern uint32_t rf1QueuedMs; // Of the frame in the FIFO. Read it while ax25_stateTx is set.

// radio_rf2.cpp, built only with the second radio. Name these only where radioCount
// tells that there is one.
extern const RadioPort rf2Port;
extern std::atomic<fw::radio::FrameFormat> rf2Format;
bool tx2Enqueue(uint8_t *data, size_t len, uint32_t queuedMs); // Any task, no lock needed.

// The radios of this build, RF1 first.
#ifdef RF2
constexpr const RadioPort *radioPorts[] = {&rf1Port, &rf2Port};
#else
constexpr const RadioPort *radioPorts[] = {&rf1Port};
#endif
constexpr uint8_t radioCount = sizeof(radioPorts) / sizeof(radioPorts[0]);
static_assert(radioCount == fw::feature::radios, "The application hands over the settings of as many");
