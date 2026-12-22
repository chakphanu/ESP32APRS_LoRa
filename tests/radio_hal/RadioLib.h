#pragma once
#include "Arduino.h"
#include <vector>

#define RADIOLIB_NC UINT32_MAX
#define RADIOLIB_SX127X_RXCONTINUOUS 0
#define RADIOLIB_ERR_NONE 0
// SX126x SetTxParams ramp codes, same values as RadioLib SX126x.h.
#define RADIOLIB_SX126X_PA_RAMP_200U 0x04
#define RADIOLIB_SX126X_PA_RAMP_1700U 0x06

struct ArduinoHal { ArduinoHal(SPIClass &, SPISettings) {} };
inline int streamResult = RADIOLIB_ERR_NONE;
struct Module {
    Module(ArduinoHal *, int, int, int, int) {}
    int SPIcheckStream() { ++streamChecks; return streamResult; } // GetStatus
    static inline int streamChecks = 0;
};

enum class Call { BeginLora, BeginFsk, Ramp };
inline std::vector<Call> calls;
inline int ramp = -1;       // Ramp code left in the chip.
inline int beginResult = RADIOLIB_ERR_NONE;
inline int receiveResult = RADIOLIB_ERR_NONE;

#define FAKE(name) template<class... A> int name(A...) { return 0; }
template<int Model>
struct Chip {
    explicit Chip(Module *) {}
    // RadioLib ends both begins with setOutputPower(), which selects 200 us.
    template<class... A> int begin(A...) { return started(Call::BeginLora); }
    template<class... A> int beginFSK(A...) { return started(Call::BeginFsk); }
    template<class... A> int beginGFSK(A...) { return started(Call::BeginFsk); }
    int setPaRampTime(uint8_t code) { calls.push_back(Call::Ramp); ramp = code; return 0; }
    FAKE(autoLDRO) FAKE(clearFifoFullAction) FAKE(disableAddressFiltering) FAKE(disableBitSync)
    FAKE(fifoAdd) FAKE(fifoGet) FAKE(finishTransmit) FAKE(fixedPacketLengthMode) FAKE(forceLDRO)
    FAKE(getFrequencyError) FAKE(getPacketLength) FAKE(getRSSI) FAKE(getSNR) FAKE(readData)
    FAKE(scanChannel) FAKE(setCRC) FAKE(setCurrentLimit) FAKE(setDataShaping) FAKE(setDIOMapping)
    FAKE(setEncoding) FAKE(setFifoEmptyAction) FAKE(setFifoFullAction) FAKE(setFrequency)
    FAKE(setGain) FAKE(setOOK) FAKE(setOutputPower) FAKE(setPacketReceivedAction)
    FAKE(setRfSwitchPins) FAKE(setRSSIThreshold) FAKE(setRxBoostedGainMode) FAKE(setSyncWord)
    FAKE(sleep) FAKE(startTransmit) FAKE(transmit)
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
