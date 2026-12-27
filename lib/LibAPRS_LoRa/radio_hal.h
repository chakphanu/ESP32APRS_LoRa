#include "Arduino.h"
#include <RadioLib.h>
#include "radio_policy.h"
#include <type_traits>
#pragma once


class IRadioHal {
public:
  virtual int16_t begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage) = 0;
  virtual int16_t begin() = 0;
  virtual int16_t beginFSK(float freq = 434.0, float br = 48.0, float freqDev = 50.0, float rxBw = 125.0, int8_t power = 10, uint16_t preambleLength = 16, bool enableOOK = false, float tcxoVoltage = 1.6, bool useRegulatorLDO = false) = 0;
  virtual int16_t autoLDRO() = 0;
  virtual int16_t forceLDRO(bool enable) = 0;
  virtual int16_t setCRC(uint8_t len,	uint16_t initial = 0x1D0F, uint16_t polynomial = 0x1021, bool inverted = true ) = 0;
  virtual int16_t setDataShaping(uint8_t sh) = 0;
  virtual void setDio0Action(void (*func)(void)) = 0;
  // This and the transmits fail when the chip has lost its settings by a reset.
  virtual int16_t startReceive(uint8_t len = 0, uint8_t mode = RADIOLIB_SX127X_RXCONTINUOUS) = 0;
  // After an error of these two the PA may still be on. Call finishTransmit()
  // before anything that moves the RF switch, such as a receiver start.
  // Blocks until the frame is sent, at most for limitMs. sent: the chip has reported
  // the end of the frame, also when it failed after that.
  virtual int16_t transmit(uint8_t* data, size_t len, uint32_t limitMs, bool &sent) = 0;
  virtual int16_t startTransmit(uint8_t* data, size_t len, uint8_t addr = 0) = 0;
  // The chip holds its interrupt pin high from the end of a transmit until
  // finishTransmit(). An interrupt alone can still be one of the receiver.
  virtual bool transmitDone() = 0;
  // Turns the PA off and then the RF switch to idle. After an error the PA may
  // still be on and the switch has not moved: only release() is allowed then.
  // Set *sent if TX_DONE arrived while waiting for BUSY or standby.
  virtual int16_t finishTransmit(bool *sent = nullptr) = 0;
  // Before the driver is replaced: PA off, by a reset when the chip does not obey,
  // and the pins of the RF switch low. responds: false saves the wait for a dead chip.
  // From here on the driver waits for BUSY only releaseBusyMs, so with sleep() it takes
  // less than 100 ms whatever the chip does. False when the chip did not obey.
  static constexpr uint32_t releaseBusyMs = 20;
  // Report a late TX_DONE before the reset clears it.
  virtual bool release(bool responds, bool &sent) = 0;
  // Asks the chip whether it is in receive mode, without a change of anything.
  virtual int16_t checkReceiver() = 0;
  // LoRa only, while the receiver runs: whether a frame is being received.
  virtual fw::radio::Reception reception() = 0;
  // Clears the flags behind reception(). An SX127x has none: its status is live.
  virtual void clearReception() = 0;
  // LoRa only, before readData() takes the frame: the coding rate that its header
  // names, 5 to 8 for 4/5 to 4/8. 0 when the chip does not tell.
  virtual uint8_t rxCodingRate() = 0;
  virtual int16_t sleep() = 0;
  virtual size_t getPacketLength(bool update = true) = 0;
  virtual int16_t readData(uint8_t* data, size_t len) = 0;
  virtual float getRSSI(bool packet = true, bool skipReceive = false) = 0;
  virtual float getSNR() = 0;
  virtual float getFrequencyError(bool autoCorrect = false) = 0;
  virtual int16_t fixedPacketLengthMode(uint8_t len) = 0;
  virtual int16_t setSyncWord(uint8_t* syncWord, uint8_t len) = 0;
  virtual int16_t setFrequency(float freq) = 0;
  virtual int16_t setEncoding(uint8_t encoding) = 0;
  virtual void setRfSwitchPins(int8_t rxEnPin, int8_t txEnPin) = 0;
  virtual bool fifoAdd(uint8_t* data, int totalLen, int* remLen) = 0;
  virtual bool fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen);
  virtual void setFifoEmptyAction(void (*func)(void)) = 0;
  virtual void setFifoFullAction(void (*func)(void)) = 0;
  virtual int16_t setCurrentLimit(float currentLimit) = 0;
  virtual int16_t setOutputPower(int8_t power) = 0;
  virtual int16_t setRxBoostedGainMode(bool rxbgm) = 0;
  // One LoRa CAD. SPI_CMD_TIMEOUT when the chip gives no result within limitMs.
  virtual int16_t scanChannel(uint32_t limitMs) = 0;
};


template <typename T>
class RadioHal : public IRadioHal {
public:
  RadioHal(SPIClass &spi, int8_t cs, int8_t irq, int8_t reset, int8_t gpio)
    : hal(spi, SPISettings(2000000, MSBFIRST, SPI_MODE0)),
      module(&hal, cs, irq, reset, gpio), chip(&module), radio(&chip) {}

  RadioHal(const RadioHal &) = delete;
  RadioHal &operator=(const RadioHal &) = delete;

  int16_t begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage);
  int16_t begin();
  int16_t beginFSK(float freq = 434.0, float br = 48.0, float freqDev = 50.0, float rxBw = 125.0, int8_t power = 10, uint16_t preambleLength = 16, bool enableOOK = false, float tcxoVoltage = 1.6, bool useRegulatorLDO = false);

  int16_t autoLDRO();

  int16_t forceLDRO(bool enable);

  int16_t setCRC(uint8_t len,	uint16_t initial = 0x1D0F, uint16_t polynomial = 0x1021, bool inverted = true );
  
  int16_t setDataShaping(uint8_t sh)
  {
    return radio->setDataShaping(sh);
  }

  void setDio0Action(void (*func)(void));

  int16_t startReceive(uint8_t len = 0, uint8_t mode = RADIOLIB_SX127X_RXCONTINUOUS);

  int16_t transmit(uint8_t* data, size_t len, uint32_t limitMs, bool &sent);

  int16_t startTransmit(uint8_t* data, size_t len, uint8_t addr = 0);

  bool transmitDone();
  int16_t finishTransmit(bool *sent = nullptr);
  bool release(bool responds, bool &sent);
  int16_t checkReceiver();
  fw::radio::Reception reception();
  void clearReception();
  uint8_t rxCodingRate();

  bool fifoAdd(uint8_t* data, int totalLen, int* remLen);
  bool fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen);
  
  int16_t setCurrentLimit(float currentLimit);

  int16_t setOutputPower(int8_t power);

  void setFifoEmptyAction(void (*func)(void));

  void setFifoFullAction(void (*func)(void));

  int16_t setRxBoostedGainMode(bool rxbgm);
  // {
  //   radio->setFifoEmptyAction(func);
  // }

  // The scanChannel() of RadioLib, which waits for the interrupt without a limit.
  int16_t scanChannel(uint32_t limitMs)
  {
    const int16_t state = radio->startChannelScan();
    if (state != RADIOLIB_ERR_NONE)
      return state;
    const uint32_t start = millis();
    for (;;)
    {
      // Take the time first: the task may be paused before it reads the pin.
      const bool late = millis() - start > limitMs;
      // DIO0 on an SX127x means CadDone. The IRQ flags also report
      // CadDetected when DIO1 is not wired or both pins rose together.
      if (pinHigh(module.getIrq()))
        return radio->getChannelScanResult();
      if (late)
        return RADIOLIB_ERR_SPI_CMD_TIMEOUT;
      delay(1);
      if (sx127x && pinHigh(module.getGpio()))
        return RADIOLIB_PREAMBLE_DETECTED;
    }
  }

  int16_t sleep()
  {
    return radio->sleep();
  }

  size_t getPacketLength(bool update = true)
  {
    return radio->getPacketLength(update);
  }

  int16_t readData(uint8_t* data, size_t len)
  {
    return radio->readData(data, len);
  }

  float getRSSI(bool packet = true, bool skipReceive = false);


  float getSNR()
  {
    return radio->getSNR();
  }

  float getFrequencyError(bool autoCorrect = false);

  int16_t fixedPacketLengthMode(uint8_t len);

  int16_t setSyncWord(uint8_t* syncWord, uint8_t len)
  {
    return radio->setSyncWord(syncWord, len);
  }
  
  int16_t setFrequency(float freq) 
  {
    return radio->setFrequency(freq);
  }

  int16_t setEncoding(uint8_t encoding);

  void setRfSwitchPins(int8_t rxEnPin, int8_t txEnPin)
  {
    // A single-pin RF switch (e.g. an LNA enable) is valid; a negative pin
    // means "not fitted" and has to be passed as RADIOLIB_NC.
    const uint32_t rx = (rxEnPin < 0) ? (uint32_t)RADIOLIB_NC : (uint32_t)rxEnPin;
    const uint32_t tx = (txEnPin < 0) ? (uint32_t)RADIOLIB_NC : (uint32_t)txEnPin;
    radio->setRfSwitchPins(rx, tx);
  }


private:
  static constexpr bool sx127x = std::is_base_of_v<SX127x, T>;

  // Standby without a move of the RF switch. The chip has to confirm it.
  int16_t stopPa();

  static bool pinHigh(uint32_t pin)
  {
    return pin != RADIOLIB_NC && digitalRead(pin);
  }

  // Each object borrows the preceding member. The SPI overload of Module
  // would allocate a separate ArduinoHal with no matching release.
  ArduinoHal hal;
  Module module;
  T chip;
  T *const radio;
  bool checkTxDoneOnStop = false;
};
