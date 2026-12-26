#pragma once
#include "Arduino.h"
#include <type_traits>
#include <vector>

#define RADIOLIB_NC UINT32_MAX
#define RADIOLIB_SX127X_RXCONTINUOUS 0
#define RADIOLIB_ERR_NONE 0
#define RADIOLIB_ERR_CHIP_NOT_FOUND (-2)
#define RADIOLIB_ERR_SPI_CMD_TIMEOUT (-705)
#define RADIOLIB_ERR_SPI_CMD_FAILED (-707)
#define RADIOLIB_ERR_TX_TIMEOUT (-5)
#define RADIOLIB_SX127X_REG_OP_MODE 0x01
#define RADIOLIB_SX126X_RX_TIMEOUT_NONE 0
#define RADIOLIB_SX126X_IRQ_RX_DEFAULT 0x262
#define RADIOLIB_SX126X_IRQ_RX_DONE 0x02
#define RADIOLIB_SX126X_IRQ_HEADER_ERR 0x20
#define RADIOLIB_SX128X_RX_TIMEOUT_NONE 0
#define RADIOLIB_SX128X_IRQ_RX_DEFAULT 0x4062
#define RADIOLIB_SX128X_IRQ_RX_DONE 0x02
#define RADIOLIB_SX128X_IRQ_HEADER_ERROR 0x20
#define RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED 0x04
#define RADIOLIB_SX126X_IRQ_HEADER_VALID 0x10
#define RADIOLIB_SX128X_IRQ_PREAMBLE_DETECTED 0x8000
#define RADIOLIB_SX128X_IRQ_HEADER_VALID 0x10
#define RADIOLIB_SX126X_CMD_CLEAR_IRQ_STATUS 0x02
#define RADIOLIB_SX128X_CMD_CLEAR_IRQ_STATUS 0x97
#define RADIOLIB_SX127X_REG_OCP 0x0B
#define RADIOLIB_SX126X_REG_TX_CLAMP_CONFIG 0x08D8
// Coding rate of the last LoRa header of an SX126x. The driver has no name for it.
inline uint8_t headerRegister;
#define RADIOLIB_SX128X_REG_SYNC_WORD_3_BYTE_4 0x09D8
#define RADIOLIB_SX127X_STANDBY 0x01
#define RADIOLIB_SX127X_LORA 0x80
#define RADIOLIB_SX126X_STANDBY_RC 0x00
#define RADIOLIB_SX126X_CMD_SET_STANDBY 0x80
#define RADIOLIB_SX126X_CMD_GET_STATUS 0xC0
#define RADIOLIB_PREAMBLE_DETECTED (-14)
#define RADIOLIB_CHANNEL_FREE (-15)
// SX126x SetTxParams ramp codes, same values as RadioLib SX126x.h.
#define RADIOLIB_SX126X_PA_RAMP_200U 0x04
#define RADIOLIB_SX126X_PA_RAMP_1700U 0x06

// What the chip reports of a reception, the flags asked for by the last receiver
// start and the last interrupt clear.
inline uint16_t irqStatus, clearedFlags;
inline uint8_t modemStatus, clearCommand;
inline uint32_t rxFlags, rxMask;
struct ArduinoHal { ArduinoHal(SPIClass &, SPISettings) {} };
inline int streamResult = RADIOLIB_ERR_NONE;
struct Module {
    struct { uint32_t timeout = 1000; } spiConfig;
    int irq, gpio;
    Module(ArduinoHal *, int, int i, int, int g) : irq(i), gpio(g) {}
    uint32_t getIrq() const { return irq; }
    uint32_t getGpio() const { return gpio; }
    int SPIcheckStream() { ++streamChecks; return streamResult; } // GetStatus
    // Real transfers are tested by tests/radio_pa.
    enum { MODE_IDLE };
    void setRfSwitchState(int) {}
    int SPIwriteStream(uint16_t command, uint8_t *data, size_t length) {
        if (length == 2) { clearCommand = command; clearedFlags = data[0] << 8 | data[1]; }
        return 0;
    }
    template<class... A> int SPIreadStream(A...) { return 0; }
    template<class... A> int SPIsetRegValue(A...) { return 0; }
    template<class... A> int SPIgetRegValue(A...) { return 0; }
    // As every begin leaves the PA clamping, and the mark of an SX128x.
    int SPIreadRegister(int address) {
        if (address == 0x0749)
            return headerRegister;
        return address == RADIOLIB_SX128X_REG_SYNC_WORD_3_BYTE_4 ? 0x5A : 0xDE;
    }
    template<class... A> void SPIwriteRegister(A...) {}
    static inline int streamChecks = 0;
};

enum class Call { BeginLora, BeginFsk, Ramp };
inline std::vector<Call> calls;
inline int ramp = -1;       // Ramp code left in the chip.
inline int beginResult = RADIOLIB_ERR_NONE;
inline int rampResult, switchResult;
inline bool switched = false; // DIO2 drives the RF switch.
inline int receiveResult = RADIOLIB_ERR_NONE;

#define FAKE(name) template<class... A> int name(A...) { return 0; }
inline int sentPower, fixedBytes;
inline int scans, scanStart, scanResult;
struct SX127x {};
struct SX128x {};
struct NoBase {};
template<int Model>
struct Chip : std::conditional_t<Model / 10 == 127, SX127x,
                                 std::conditional_t<Model / 10 == 128, SX128x, NoBase>> {
    explicit Chip(Module *) {}
    int fixedPacketLengthMode(uint8_t bytes) { fixedBytes = bytes; return 0; }
    // RadioLib ends both begins with setOutputPower(), which selects 200 us.
    template<class... A> int begin(A...) { return started(Call::BeginLora); }
    template<class... A> int beginFSK(A...) { return started(Call::BeginFsk); }
    template<class... A> int beginGFSK(A...) { return started(Call::BeginFsk); }
    int setPaRampTime(uint8_t code) { calls.push_back(Call::Ramp); ramp = code; return rampResult; }
    int setDio2AsRfSwitch(bool on) { switched = on; return switchResult; }
    FAKE(autoLDRO) FAKE(clearFifoFullAction) FAKE(disableAddressFiltering) FAKE(disableBitSync)
    FAKE(fifoAdd) FAKE(fifoGet) FAKE(finishTransmit) FAKE(forceLDRO)
    FAKE(getFrequencyError) FAKE(getPacketLength) FAKE(getRSSI) FAKE(getSNR) FAKE(readData)
    FAKE(setCRC) FAKE(setCurrentLimit) FAKE(setDataShaping) FAKE(setDIOMapping)
    FAKE(setEncoding) FAKE(setFifoEmptyAction) FAKE(setFifoFullAction) FAKE(setFrequency)
    FAKE(setGain) FAKE(setOOK) FAKE(setPacketReceivedAction)
    FAKE(setRfSwitchPins) FAKE(setRSSIThreshold) FAKE(setRxBoostedGainMode) FAKE(setSyncWord)
    FAKE(sleep) FAKE(startTransmit) FAKE(standby) FAKE(getTimeOnAir) FAKE(reset)
    int startChannelScan() { ++scans; return scanStart; }
    int getChannelScanResult() { return scanResult; }
    int setOutputPower(int dBm) { sentPower = dBm; return 0; }
    int startReceive(uint32_t = 0, uint32_t flags = 0, uint32_t mask = 0) {
        rxFlags = flags;
        rxMask = mask;
        return receiveResult;
    }
    uint16_t getIrqStatus() { return irqStatus; }
    uint8_t getModemStatus() { return modemStatus; }
private:
    int started(Call call) {
        calls.push_back(call);
        ramp = RADIOLIB_SX126X_PA_RAMP_200U;
        return beginResult;
    }
};
#undef FAKE
using SX1272 = Chip<1272>; using SX1273 = Chip<1273>;
using SX1276 = Chip<1276>; using SX1278 = Chip<1278>; using SX1279 = Chip<1279>;
using SX1262 = Chip<1262>; using SX1268 = Chip<1268>;
using SX1280 = Chip<1280>; using SX1281 = Chip<1281>; using SX1282 = Chip<1282>;
