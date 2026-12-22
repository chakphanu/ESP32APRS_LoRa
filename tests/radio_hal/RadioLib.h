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
#define RADIOLIB_SX127X_REG_OCP 0x0B
#define RADIOLIB_SX126X_REG_TX_CLAMP_CONFIG 0x08D8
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
    template<class... A> int SPIwriteStream(A...) { return 0; }
    template<class... A> int SPIreadStream(A...) { return 0; }
    template<class... A> int SPIsetRegValue(A...) { return 0; }
    template<class... A> int SPIgetRegValue(A...) { return 0; }
    // As every begin leaves the PA clamping.
    template<class... A> int SPIreadRegister(A...) { return 0xDE; }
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
inline int sentPower;
inline int scans, scanStart, scanResult;
struct SX127x {};
struct SX128x;
struct NoBase {};
template<int Model>
struct Chip : std::conditional_t<Model / 10 == 127, SX127x, NoBase> {
    explicit Chip(Module *) {}
    // RadioLib ends both begins with setOutputPower(), which selects 200 us.
    template<class... A> int begin(A...) { return started(Call::BeginLora); }
    template<class... A> int beginFSK(A...) { return started(Call::BeginFsk); }
    template<class... A> int beginGFSK(A...) { return started(Call::BeginFsk); }
    int setPaRampTime(uint8_t code) { calls.push_back(Call::Ramp); ramp = code; return rampResult; }
    int setDio2AsRfSwitch(bool on) { switched = on; return switchResult; }
    FAKE(autoLDRO) FAKE(clearFifoFullAction) FAKE(disableAddressFiltering) FAKE(disableBitSync)
    FAKE(fifoAdd) FAKE(fifoGet) FAKE(finishTransmit) FAKE(fixedPacketLengthMode) FAKE(forceLDRO)
    FAKE(getFrequencyError) FAKE(getPacketLength) FAKE(getRSSI) FAKE(getSNR) FAKE(readData)
    FAKE(setCRC) FAKE(setCurrentLimit) FAKE(setDataShaping) FAKE(setDIOMapping)
    FAKE(setEncoding) FAKE(setFifoEmptyAction) FAKE(setFifoFullAction) FAKE(setFrequency)
    FAKE(setGain) FAKE(setOOK) FAKE(setPacketReceivedAction)
    FAKE(setRfSwitchPins) FAKE(setRSSIThreshold) FAKE(setRxBoostedGainMode) FAKE(setSyncWord)
    FAKE(sleep) FAKE(startTransmit) FAKE(standby) FAKE(getTimeOnAir) FAKE(reset)
    int startChannelScan() { ++scans; return scanStart; }
    int getChannelScanResult() { return scanResult; }
    int setOutputPower(int dBm) { sentPower = dBm; return 0; }
    template<class... A> int startReceive(A...) { return receiveResult; }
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
