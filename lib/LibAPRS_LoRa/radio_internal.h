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
#include "../../include/radio/rx_info.h"
#include "radio_hooks.h"

// Shared by the files that drive the radios. Nothing outside this library
// includes it. Unless noted, callers hold radioMutex.

#define MAX_RFBUFF 255

// RF1 prepends these flags in APRS_poll before NRZI and scrambling.
// RF2 passes the complete packet directly to startTransmit.
static constexpr size_t G3RUH_TX_FLAGS = 7;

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

inline fw::radio::RadioSettings settingsOf(const RadioConfig &c, const RadioConfig &bus)
{
    return {c.en, c.type, c.mode, c.ax25, c.cad, c.dio1_gpio,
            static_cast<float>(c.lna_ext), c.rx_boost, c.bw,
            bus.sclk_gpio, bus.miso_gpio, bus.mosi_gpio,
            c.nss_gpio, c.dio0_gpio, c.reset_gpio, c.rx_gpio, c.tx_gpio,
            c.freq, c.freq_offset, c.br, c.sf, c.cr, c.sync, c.power,
            c.preamble, c.shaping, c.encoding};
}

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
// Set a radio up with the captured settings. RF2 refuses while it transmits.
bool setUpRf1();
#ifdef RF2
bool setUpRf2();
#endif

// Of one radio that is not resting. Both locks are held.
RestAnswer mayRest(const RadioPort &port, const fw::radio::LinkFacts &facts);

// radio_rf1.cpp
extern TaskHandle_t fifoTaskHandle;
extern const RadioPort rf1Port;
extern std::atomic<fw::radio::FrameFormat> rf1Format; // Of the captured settings.
extern uint32_t rf1QueuedMs; // Of the frame in the FIFO. Read it while ax25_stateTx is set.
void captureRf1Settings(const Configuration &c); // Also needs fifoMutex.
bool pollRf1();
RestAnswer rf1MayRest(bool &frameWaits); // Both locks are held.
void dropRf1Frame();

#ifdef RF2
// radio_rf2.cpp
extern RadioSlot radioSlot1; // In LibAPRS.cpp, like radioSlot.
extern const RadioPort rf2Port;
extern std::atomic<bool> rf2TxActive; // Set until the poll has finished the transmit.
extern std::atomic<fw::radio::FrameFormat> rf2Format;
void captureRf2Settings(const Configuration &c); // Also needs fifoMutex.
bool pollRf2();
RestAnswer rf2MayRest(bool &frameWaits); // Both locks are held.
void dropRf2Frame();
bool tx2Enqueue(uint8_t *data, size_t len, uint32_t queuedMs); // Any task, no lock needed.
inline bool rf2Enabled() { return rf2Format.load().enabled; }

// The radios of this build, RF1 first, for what every radio gets alike.
constexpr const RadioPort *radioPorts[] = {&rf1Port, &rf2Port};
#else
// Without the second radio: it is never on air, has no frame and lets the other one rest.
constexpr bool rf2TxActive = false;
inline bool rf2Enabled() { return false; }
inline void captureRf2Settings(const Configuration &) {}
inline bool pollRf2() { return false; }
inline RestAnswer rf2MayRest(bool &) { return RestAnswer::Resting; }
inline void dropRf2Frame() {}

constexpr const RadioPort *radioPorts[] = {&rf1Port};
#endif
constexpr uint8_t radioCount = sizeof(radioPorts) / sizeof(radioPorts[0]);
