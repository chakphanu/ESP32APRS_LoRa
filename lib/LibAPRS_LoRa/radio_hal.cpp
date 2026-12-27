#include "radio_hal.h"
#include "../../include/board/profile.h"

// An SX126x or SX128x shows only with the next command that it refused the last
// one. Asks for that status after a call that must not fail unseen.
static int16_t obeyed(int16_t state, Module &module)
{
    return state == RADIOLIB_ERR_NONE ? module.SPIcheckStream() : state;
}

template <typename Chip>
static constexpr bool isSX128x = std::is_base_of_v<SX128x, Chip>;

// An SX128x has no register that every begin changes. This is the third sync word,
// which RadioLib never enables.
static constexpr uint32_t sx128xMark = RADIOLIB_SX128X_REG_SYNC_WORD_3_BYTE_4;
static constexpr uint8_t markValue = 0x5A;

// A reset, as by a break of the supply, takes frequency, PA ramp and switch from a
// chip that still obeys and can even be told to receive. Reads a register that is
// different after each begin and after a reset.
template <typename Chip>
static int16_t settingsKept(Module &module)
{
    for (int tries = 0; tries < 2; tries++)
    {
        bool kept;
        if constexpr (std::is_base_of_v<SX127x, Chip>)
            kept = module.SPIgetRegValue(RADIOLIB_SX127X_REG_OCP, 5, 0) != 0x2B; // 100 mA, never set here.
        else if constexpr (isSX128x<Chip>)
            kept = module.SPIreadRegister(sx128xMark) == markValue;
        else // RadioLib widens the PA clamping of an SX1262 and SX1268.
            kept = (module.SPIreadRegister(RADIOLIB_SX126X_REG_TX_CLAMP_CONFIG) & 0x1E) == 0x1E;
        if (kept)
            return RADIOLIB_ERR_NONE;
    }
    return RADIOLIB_ERR_SPI_CMD_FAILED;
}

// Sets the frequency of a begin again. RadioLib does not see when the chip refuses
// it, and would then send on another one.
template <typename Chip>
static int16_t tuned(Chip &radio, Module &module, float freq)
{
    if constexpr (isSX128x<Chip>)
        return obeyed(radio.setFrequency(freq), module);
    else
        return obeyed(radio.setFrequency(freq, false), module); // Without a new calibration.
}

// Ends every begin of an SX128x.
template <typename Chip>
static int16_t marked(int16_t state, Chip &radio, Module &module, float freq)
{
    if (state == RADIOLIB_ERR_NONE)
        state = tuned(radio, module, freq);
    if (state == RADIOLIB_ERR_NONE)
        module.SPIwriteRegister(sx128xMark, markValue);
    return state;
}

// The receiver of an SX126x or SX128x stops after each frame, so that the next one
// cannot land in the buffer before the poll has read this one: RadioLib reads the
// length of the last frame but always from the start of the buffer. A LoRa header
// error stops it too and must be told, or the radio stays deaf. Preamble and header
// only set their flags, for reception(): they are not on the interrupt pin.
template <typename Chip>
static int16_t listenOnce(Chip &radio)
{
    if constexpr (isSX128x<Chip>)
        return radio.startReceive(RADIOLIB_SX128X_RX_TIMEOUT_NONE,
                                  RADIOLIB_SX128X_IRQ_RX_DEFAULT | RADIOLIB_SX128X_IRQ_PREAMBLE_DETECTED |
                                      RADIOLIB_SX128X_IRQ_HEADER_VALID,
                                  RADIOLIB_SX128X_IRQ_RX_DONE | RADIOLIB_SX128X_IRQ_HEADER_ERROR);
    else
        return radio.startReceive(RADIOLIB_SX126X_RX_TIMEOUT_NONE,
                                  RADIOLIB_SX126X_IRQ_RX_DEFAULT | RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED |
                                      RADIOLIB_SX126X_IRQ_HEADER_VALID,
                                  RADIOLIB_SX126X_IRQ_RX_DONE | RADIOLIB_SX126X_IRQ_HEADER_ERR);
}

// Ends every receiver start: the chip receives, and with its settings. An SX127x
// reads its mode back itself.
template <typename Chip>
static int16_t started(int16_t state, Module &module)
{
    if constexpr (!std::is_base_of_v<SX127x, Chip>)
        state = obeyed(state, module);
    return state == RADIOLIB_ERR_NONE ? settingsKept<Chip>(module) : state;
}

// Belongs to every begin: what the PA needs before it may send. RadioLib has asked
// for the switch, but does not see when the chip refuses it.
template <typename Chip>
static int16_t preparePa(Chip &radio, Module &module, float freq)
{
    int16_t state = settingsKept<Chip>(module);
    if (state == RADIOLIB_ERR_NONE)
        state = tuned(radio, module, freq);
    if (state == RADIOLIB_ERR_NONE)
        state = obeyed(radio.setDio2AsRfSwitch(true), module);
    if constexpr (fw::board::profile.radio[0].slowRamp)
    {
        if (state == RADIOLIB_ERR_NONE)
            return obeyed(radio.setPaRampTime(RADIOLIB_SX126X_PA_RAMP_1700U), module);
    }
    return state;
}

template<>
int16_t RadioHal<SX1272>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{   
    if (power>=17) radio->setCurrentLimit(150);
    return radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, gain);
}
template<>
int16_t RadioHal<SX1272>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1273>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{   
    if (power>=17) radio->setCurrentLimit(150);
    return radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, gain);
}
template<>
int16_t RadioHal<SX1273>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1276>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{   
    if (power>=17) radio->setCurrentLimit(150);
    return radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, gain);
}
template<>
int16_t RadioHal<SX1276>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1278>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{ 
    
    if (power>=17) radio->setCurrentLimit(150);
    //radio->setDIOMapping(5,0x00);
    //radio->setDIOMapping(5,0x07);    
    return radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, gain);
}
template<>
int16_t RadioHal<SX1278>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1279>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{   
    if (power>=17) radio->setCurrentLimit(150);
    return radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, gain);
}
template<>
int16_t RadioHal<SX1279>::begin()
{
    return radio->begin();
}


template<>
int16_t RadioHal<SX1268>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{
    if (power>=17) radio->setCurrentLimit(150);
    const int16_t state = radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, tcxoVoltage);
    return state == RADIOLIB_ERR_NONE ? preparePa(*radio, module, freq) : state;
}
template<>
int16_t RadioHal<SX1268>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1262>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{
    // 140 mA is the SX1262 maximum OCP setting (150 was rejected by the chip).
    if (power>=17) radio->setCurrentLimit(140);
    int16_t state = radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, tcxoVoltage);
    if (state == RADIOLIB_ERR_NONE)
        state = preparePa(*radio, module, freq);
    return state;
}
template<>
int16_t RadioHal<SX1262>::begin()
{
    return radio->begin();
}

// template<>
// int16_t RadioHal<SX1231>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
// {
//     return radio->begin(freq, br, freqDev, rxBw, power, preambleLength);
// }

// template<>
// int16_t RadioHal<SX1233>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
// {
//     return radio->begin(freq, br, freqDev, rxBw, power, preambleLength);
// }

// template<>
// int16_t RadioHal<SX1261>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
// {
//     if (power>=17) radio->setCurrentLimit(150);
//     return radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength, tcxoVoltage);
// }
// template<>
// int16_t RadioHal<SX1261>::begin()
// {
//     return radio->begin();
// }


template<>
int16_t RadioHal<SX1280>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{
    return marked(radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength), *radio, module, freq);
}
template<>
int16_t RadioHal<SX1280>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1281>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{
    return marked(radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength), *radio, module, freq);
}
template<>
int16_t RadioHal<SX1281>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1282>::begin(float freq, float bw, uint8_t sf, uint8_t cr, uint8_t syncWord, int8_t power, uint16_t preambleLength, uint8_t gain, float tcxoVoltage)
{
    return marked(radio->begin(freq, bw, sf, cr, syncWord, power, preambleLength), *radio, module, freq);
}
template<>
int16_t RadioHal<SX1282>::begin()
{
    return radio->begin();
}

template<>
int16_t RadioHal<SX1279>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    return radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, enableOOK);
}

template<>
int16_t RadioHal<SX1278>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    return radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, enableOOK);
}

template<>
int16_t RadioHal<SX1276>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    return radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, enableOOK);
}

template<>
int16_t RadioHal<SX1272>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    return radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, enableOOK);
}

template<>
int16_t RadioHal<SX1273>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    return radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, enableOOK);
}

template<>
int16_t RadioHal<SX1268>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    const int16_t state = radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, tcxoVoltage, useRegulatorLDO);
    return state == RADIOLIB_ERR_NONE ? preparePa(*radio, module, freq) : state;
}

template<>
int16_t RadioHal<SX1262>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    if (power>=17) radio->setCurrentLimit(150);
    int16_t state = radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, tcxoVoltage, useRegulatorLDO);
    if (state == RADIOLIB_ERR_NONE)
        state = preparePa(*radio, module, freq);
    return state;
}

// template<>
// int16_t RadioHal<SX1261>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
// {
//     if (power>=17) radio->setCurrentLimit(150);
//     return radio->beginFSK(freq, br, freqDev, rxBw, power, preambleLength, tcxoVoltage, useRegulatorLDO);
// }

template<>
int16_t RadioHal<SX1280>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    return marked(radio->beginGFSK(freq, br, freqDev, power, preambleLength), *radio, module, freq);
}

template<>
float RadioHal<SX1280>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI();
}

template<>
int16_t RadioHal<SX1281>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    return marked(radio->beginGFSK(freq, br, freqDev, power, preambleLength), *radio, module, freq);
}

template<>
float RadioHal<SX1281>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI();
}

template<>
int16_t RadioHal<SX1282>::beginFSK(float freq, float br, float freqDev, float rxBw, int8_t power, uint16_t preambleLength, bool enableOOK, float tcxoVoltage, bool useRegulatorLDO)
{
    return marked(radio->beginGFSK(freq, br, freqDev, power, preambleLength), *radio, module, freq);
}

template<>
float RadioHal<SX1282>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI();
}

template<>
float RadioHal<SX1268>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet);
}

template<>
float RadioHal<SX1262>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet);
}

// template<>
// float RadioHal<SX1261>::getRSSI(bool packet,bool skipReceive)
// {
//     return radio->getRSSI(packet);
// }

// template<>
// float RadioHal<SX1231>::getRSSI(bool packet,bool skipReceive)
// {
//     return radio->getRSSI();
// }

// template<>
// float RadioHal<SX1233>::getRSSI(bool packet,bool skipReceive)
// {
//     return radio->getRSSI();
// }

template<>
float RadioHal<SX1279>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet,skipReceive);
}

template<>
float RadioHal<SX1278>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet,skipReceive);
}

template<>
float RadioHal<SX1276>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet,skipReceive);
}

template<>
float RadioHal<SX1273>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet,skipReceive);
}

template<>
float RadioHal<SX1272>::getRSSI(bool packet,bool skipReceive)
{
    return radio->getRSSI(packet,skipReceive);
}



template<>
float RadioHal<SX1268>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError();
}

template<>
float RadioHal<SX1262>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError();
}

// template<>
// float RadioHal<SX1261>::getFrequencyError(bool autoCorrect)
// {
//     return radio->getFrequencyError();
// }


template<>
float RadioHal<SX1280>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError();
}

template<>
float RadioHal<SX1281>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError();
}

template<>
float RadioHal<SX1282>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError();
}

template<>
float RadioHal<SX1279>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError(autoCorrect);
}

template<>
float RadioHal<SX1278>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError(autoCorrect);
}

template<>
float RadioHal<SX1276>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError(autoCorrect);
}

template<>
float RadioHal<SX1273>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError(autoCorrect);
}

template<>
float RadioHal<SX1272>::getFrequencyError(bool autoCorrect)
{
    return radio->getFrequencyError(autoCorrect);
}

template<>
void RadioHal<SX1268>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1262>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

// template<>
// void RadioHal<SX1261>::setDio0Action(void (*func)(void))
// {
//     radio->setPacketReceivedAction(func);
// }

// template<>
// void RadioHal<SX1231>::setDio0Action(void (*func)(void))
// {
//     radio->setPacketReceivedAction(func);
// }

// template<>
// void RadioHal<SX1233>::setDio0Action(void (*func)(void))
// {
//     radio->setPacketReceivedAction(func);
// }

template<>
void RadioHal<SX1279>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1278>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);

}

template<>
void RadioHal<SX1276>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1273>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1272>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1280>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1281>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
void RadioHal<SX1282>::setDio0Action(void (*func)(void))
{
    radio->setPacketReceivedAction(func);
}

template<>
int16_t RadioHal<SX1279>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1279>(radio->startReceive(len, mode), module);
}

template<>
int16_t RadioHal<SX1278>::startReceive(uint8_t len, uint8_t mode)
{
    //radio->setRSSIThreshold(-90.0);
    //radio->setOOK(false);
    // radio->disableAddressFiltering();
    //radio->disableBitSync();
    // radio->fixedPacketLengthMode(64);
    //radio->setGain(6);
    return started<SX1278>(radio->startReceive(len, mode), module);
}

template<>
int16_t RadioHal<SX1276>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1276>(radio->startReceive(len, mode), module);
}

template<>
int16_t RadioHal<SX1273>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1273>(radio->startReceive(len, mode), module);
}

template<>
int16_t RadioHal<SX1272>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1272>(radio->startReceive(len, mode), module);
}

template<>
int16_t RadioHal<SX1268>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1268>(listenOnce(*radio), module);
}

template<>
int16_t RadioHal<SX1262>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1262>(listenOnce(*radio), module);
}

// template<>
// int16_t RadioHal<SX1261>::startReceive(uint8_t len, uint8_t mode)
// {
//     return radio->startReceive(len);
// }

// template<>
// int16_t RadioHal<SX1231>::startReceive(uint8_t len, uint8_t mode)
// {
//     return radio->startReceive();
// }

// template<>
// int16_t RadioHal<SX1233>::startReceive(uint8_t len, uint8_t mode)
// {
//     return radio->startReceive();
// }

template<>
int16_t RadioHal<SX1280>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1280>(listenOnce(*radio), module);
}

template<>
int16_t RadioHal<SX1280>::autoLDRO()
{
    return 0;
}

template<>
int16_t RadioHal<SX1281>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1281>(listenOnce(*radio), module);
}

template<>
int16_t RadioHal<SX1281>::autoLDRO()
{
    return 0;
}

template<>
int16_t RadioHal<SX1282>::startReceive(uint8_t len, uint8_t mode)
{
    return started<SX1282>(listenOnce(*radio), module);
}

template<>
int16_t RadioHal<SX1282>::autoLDRO()
{
    return 0;
}

template<>
int16_t RadioHal<SX1279>::autoLDRO()
{
    return radio->autoLDRO();
}

template<>
int16_t RadioHal<SX1278>::autoLDRO()
{
    return radio->autoLDRO();
}

template<>
int16_t RadioHal<SX1276>::autoLDRO()
{
    return radio->autoLDRO();
}

template<>
int16_t RadioHal<SX1273>::autoLDRO()
{
    return radio->autoLDRO();
}

template<>
int16_t RadioHal<SX1272>::autoLDRO()
{
    return radio->autoLDRO();
}

template<>
int16_t RadioHal<SX1268>::autoLDRO()
{
    return radio->autoLDRO();
}

template<>
int16_t RadioHal<SX1262>::autoLDRO()
{
    return radio->autoLDRO();
}

// template<>
// int16_t RadioHal<SX1261>::autoLDRO()
// {
//     return radio->autoLDRO();
// }

template<>
int16_t RadioHal<SX1279>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

template<>
int16_t RadioHal<SX1278>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

template<>
int16_t RadioHal<SX1276>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

template<>
int16_t RadioHal<SX1273>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

template<>
int16_t RadioHal<SX1272>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

template<>
int16_t RadioHal<SX1268>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

template<>
int16_t RadioHal<SX1262>::forceLDRO(bool enable)
{
    return radio->forceLDRO(enable);
}

// template<>
// int16_t RadioHal<SX1261>::forceLDRO(bool enable)
// {
//     return radio->forceLDRO(enable);
// }

template<>
int16_t RadioHal<SX1280>::forceLDRO(bool enable)
{
    return 0;
}

template<>
int16_t RadioHal<SX1281>::forceLDRO(bool enable)
{
    return 0;
}

template<>
int16_t RadioHal<SX1282>::forceLDRO(bool enable)
{
    return 0;
}

template<>
int16_t RadioHal<SX1279>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

template<>
int16_t RadioHal<SX1278>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

template<>
int16_t RadioHal<SX1276>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

template<>
int16_t RadioHal<SX1273>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

template<>
int16_t RadioHal<SX1272>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

template<>
int16_t RadioHal<SX1268>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

template<>
int16_t RadioHal<SX1262>::fixedPacketLengthMode(uint8_t len)
{
    return radio->fixedPacketLengthMode(len);
}

// template<>
// int16_t RadioHal<SX1261>::fixedPacketLengthMode(uint8_t len)
// {
//     return radio->fixedPacketLengthMode(len);
// }

// template<>
// int16_t RadioHal<SX1231>::fixedPacketLengthMode(uint8_t len)
// {
//     return radio->fixedPacketLengthMode(len);
// }

// template<>
// int16_t RadioHal<SX1233>::fixedPacketLengthMode(uint8_t len)
// {
//     return radio->fixedPacketLengthMode(len);
// }

template<>
int16_t RadioHal<SX1280>::fixedPacketLengthMode(uint8_t len)
{
    return 0;
}

template<>
int16_t RadioHal<SX1281>::fixedPacketLengthMode(uint8_t len)
{
    return 0;
}

template<>
int16_t RadioHal<SX1282>::fixedPacketLengthMode(uint8_t len)
{
    return 0;
}

template<>
int16_t RadioHal<SX1279>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
     return radio->setCRC(len==1);
}

template<>
int16_t RadioHal<SX1278>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
    return radio->setCRC(len==1);
}

template<>
int16_t RadioHal<SX1276>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
     return radio->setCRC(len==1);
}

template<>
int16_t RadioHal<SX1273>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
     return radio->setCRC(len==1);
}

template<>
int16_t RadioHal<SX1272>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
     return radio->setCRC(len==1);
}

template<>
int16_t RadioHal<SX1268>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
    return radio->setCRC(len,initial,polynomial,inverted);
}

template<>
int16_t RadioHal<SX1262>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
    return radio->setCRC(len,initial,polynomial,inverted);
}

// template<>
// int16_t RadioHal<SX1261>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
// {
//     return radio->setCRC(len,initial,polynomial,inverted);
// }

template<>
int16_t RadioHal<SX1280>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
    return 0;
}

template<>
int16_t RadioHal<SX1281>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
    return 0;
}

template<>
int16_t RadioHal<SX1282>::setCRC(uint8_t len,	uint16_t initial , uint16_t polynomial , bool inverted )
{
    return 0;
}

template<>
int16_t RadioHal<SX1272>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 0;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1273>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 0;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1276>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 0;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1278>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 0; 
    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1279>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 0;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1262>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 1;

    return radio->setEncoding(encoding);
}

// template<>
// int16_t RadioHal<SX1261>::setEncoding(uint8_t encoding) 
// {
//     if (encoding == 10)
//         encoding = 1;

//     return radio->setEncoding(encoding);
// }

// template<>
// int16_t RadioHal<SX1231>::setEncoding(uint8_t encoding) 
// {
//     if (encoding == 10)
//         encoding = 1;

//     return radio->setEncoding(encoding);
// }

// template<>
// int16_t RadioHal<SX1233>::setEncoding(uint8_t encoding) 
// {
//     if (encoding == 10)
//         encoding = 1;

//     return radio->setEncoding(encoding);
// }

template<>
int16_t RadioHal<SX1268>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 1;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1280>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 1;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1281>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 1;

    return radio->setEncoding(encoding);
}

template<>
int16_t RadioHal<SX1282>::setEncoding(uint8_t encoding) 
{
    if (encoding == 10)
        encoding = 1;

    return radio->setEncoding(encoding);
}

template<>
bool RadioHal<SX1272>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return radio->fifoAdd(data,totalLen,remLen);
}

template<>
bool RadioHal<SX1273>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return radio->fifoAdd(data,totalLen,remLen);
}

template<>
bool RadioHal<SX1276>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return radio->fifoAdd(data,totalLen,remLen);
}

template<>
bool RadioHal<SX1278>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return radio->fifoAdd(data,totalLen,remLen);
}

template<>
bool RadioHal<SX1279>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return radio->fifoAdd(data,totalLen,remLen);
}

template<>
bool RadioHal<SX1268>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return false;
}

template<>
bool RadioHal<SX1262>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return false;
}

// template<>
// bool RadioHal<SX1261>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
// {
//     return false;
// }

template<>
bool RadioHal<SX1280>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return false;
}

template<>
bool RadioHal<SX1281>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return false;
}

template<>
bool RadioHal<SX1282>::fifoAdd(uint8_t* data, int totalLen, int* remLen)
{
    return false;
}

template<>
void RadioHal<SX1272>::setFifoEmptyAction(void (*func)(void))
{
    radio->setFifoEmptyAction(func);
}

template<>
void RadioHal<SX1273>::setFifoEmptyAction(void (*func)(void))
{
    radio->setFifoEmptyAction(func);
}

template<>
void RadioHal<SX1276>::setFifoEmptyAction(void (*func)(void))
{
    radio->setFifoEmptyAction(func);
}

template<>
void RadioHal<SX1278>::setFifoEmptyAction(void (*func)(void))
{
    radio->setFifoEmptyAction(func);
}

template<>
void RadioHal<SX1279>::setFifoEmptyAction(void (*func)(void))
{
    radio->setFifoEmptyAction(func);
}

// template<>
// void RadioHal<SX1261>::setFifoEmptyAction(void (*func)(void))
// {

// }

template<>
void RadioHal<SX1262>::setFifoEmptyAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1268>::setFifoEmptyAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1280>::setFifoEmptyAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1281>::setFifoEmptyAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1282>::setFifoEmptyAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1272>::setFifoFullAction(void (*func)(void))
{
    radio->setFifoFullAction(func);
}

template<>
void RadioHal<SX1273>::setFifoFullAction(void (*func)(void))
{
    radio->setFifoFullAction(func);
}

template<>
void RadioHal<SX1276>::setFifoFullAction(void (*func)(void))
{
    radio->setFifoFullAction(func);
}

template<>
void RadioHal<SX1278>::setFifoFullAction(void (*func)(void))
{
    radio->clearFifoFullAction();
    radio->setFifoFullAction(func);
}

template<>
void RadioHal<SX1279>::setFifoFullAction(void (*func)(void))
{
    radio->setFifoFullAction(func);
}

// template<>
// void RadioHal<SX1261>::setFifoFullAction(void (*func)(void))
// {

// }

template<>
void RadioHal<SX1262>::setFifoFullAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1268>::setFifoFullAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1280>::setFifoFullAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1281>::setFifoFullAction(void (*func)(void))
{
    
}

template<>
void RadioHal<SX1282>::setFifoFullAction(void (*func)(void))
{
    
}

template<>
bool RadioHal<SX1272>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return radio->fifoGet(data,totalLen,rcvLen);
}

template<>
bool RadioHal<SX1273>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return radio->fifoGet(data,totalLen,rcvLen);
}

template<>
bool RadioHal<SX1276>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return radio->fifoGet(data,totalLen,rcvLen);
}

template<>
bool RadioHal<SX1278>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return radio->fifoGet(data,totalLen,rcvLen);
}

template<>
bool RadioHal<SX1279>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return radio->fifoGet(data,totalLen,rcvLen);
}

template<>
bool RadioHal<SX1268>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return false;
}

template<>
bool RadioHal<SX1262>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return false;
}

// template<>
// bool RadioHal<SX1261>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
// {
//     return false;
// }

template<>
bool RadioHal<SX1280>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return false;
}

template<>
bool RadioHal<SX1281>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return false;
}

template<>
bool RadioHal<SX1282>::fifoGet(volatile uint8_t* data, int totalLen, volatile int* rcvLen)
{
    return false;
}

template<>
int16_t RadioHal<SX1272>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

template<>
int16_t RadioHal<SX1273>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

template<>
int16_t RadioHal<SX1276>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

template<>
int16_t RadioHal<SX1278>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

template<>
int16_t RadioHal<SX1279>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

template<>
int16_t RadioHal<SX1268>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

template<>
int16_t RadioHal<SX1262>::setCurrentLimit(float currentLimit)
{
    return radio->setCurrentLimit(currentLimit);
}

// template<>
// int16_t RadioHal<SX1261>::setCurrentLimit(float currentLimit)
// {
//     return radio->setCurrentLimit(currentLimit);
// }

template<>
int16_t RadioHal<SX1280>::setCurrentLimit(float currentLimit)
{
    return 0;
}

template<>
int16_t RadioHal<SX1281>::setCurrentLimit(float currentLimit)
{
    return 0;
}

template<>
int16_t RadioHal<SX1282>::setCurrentLimit(float currentLimit)
{
    return 0;
}

template<>
int16_t RadioHal<SX1272>::setOutputPower(int8_t power)
{
    return radio->setOutputPower(power);
}

template<>
int16_t RadioHal<SX1273>::setOutputPower(int8_t power)
{
    return radio->setOutputPower(power);
}

template<>
int16_t RadioHal<SX1276>::setOutputPower(int8_t power)
{
    return radio->setOutputPower(power);
}

template<>
int16_t RadioHal<SX1278>::setOutputPower(int8_t power)
{
    return radio->setOutputPower(power);
}

template<>
int16_t RadioHal<SX1279>::setOutputPower(int8_t power)
{
    return radio->setOutputPower(power);
}

template<>
int16_t RadioHal<SX1268>::setOutputPower(int8_t power)
{
    return false;
}

template<>
int16_t RadioHal<SX1262>::setOutputPower(int8_t power)
{
    return false;
}

// template<>
// int16_t RadioHal<SX1261>::setOutputPower(int8_t power)
// {
//     return false;
// }

template<>
int16_t RadioHal<SX1280>::setOutputPower(int8_t power)
{
    return false;
}

template<>
int16_t RadioHal<SX1281>::setOutputPower(int8_t power)
{
    return false;
}

template<>
int16_t RadioHal<SX1282>::setOutputPower(int8_t power)
{
    return false;
}

template<>
int16_t RadioHal<SX1272>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1273>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1276>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1278>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1279>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1268>::setRxBoostedGainMode(bool rxbgm)
{
    return radio->setRxBoostedGainMode(rxbgm);
}

template<>
int16_t RadioHal<SX1262>::setRxBoostedGainMode(bool rxbgm)
{
    return radio->setRxBoostedGainMode(rxbgm);
}

// template<>
// int16_t RadioHal<SX1261>::setRxBoostedGainMode(bool rxbgm)
// {
//     return radio->setRxBoostedGainMode(rxbgm);
// }

template<>
int16_t RadioHal<SX1280>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1281>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

template<>
int16_t RadioHal<SX1282>::setRxBoostedGainMode(bool rxbgm)
{
    return 0;
}

// The mode in the status byte of an SX126x or SX128x.
template <typename T>
static uint8_t chipMode(uint8_t status)
{
    return isSX128x<T> ? status >> 5 : (status >> 4) & 7;
}

template <typename T>
int16_t RadioHal<T>::stopPa()
{
    int16_t state = RADIOLIB_ERR_NONE;
    for (int tries = 0; tries < 2; tries++)
    {
        if constexpr (sx127x)
        {
            // Let the last bit go out, as finishTransmit() of RadioLib does.
            delayMicroseconds(1000000 / 1200);
            state = module.SPIsetRegValue(RADIOLIB_SX127X_REG_OP_MODE, RADIOLIB_SX127X_STANDBY, 2, 0, 5);
        }
        else
        {
            // Command and modes are the same in both families.
            uint8_t mode = RADIOLIB_SX126X_STANDBY_RC, status = 0;
            module.SPIwriteStream(RADIOLIB_SX126X_CMD_SET_STANDBY, &mode, 1);
            if (pinHigh(module.getGpio()))
                return RADIOLIB_ERR_SPI_CMD_TIMEOUT; // BUSY for a second.
            module.SPIreadStream(RADIOLIB_SX126X_CMD_GET_STATUS, &status, 1);
            const uint8_t now = chipMode<T>(status);
            state = now == 2 || now == 3 ? RADIOLIB_ERR_NONE : RADIOLIB_ERR_SPI_CMD_FAILED;
        }
        if (state == RADIOLIB_ERR_NONE)
            break;
    }
    return state;
}

template <typename T>
int16_t RadioHal<T>::startTransmit(uint8_t *data, size_t len, uint8_t addr)
{
    bool txIrqArmed = false;
    int16_t state = settingsKept<T>(module);
    if (state == RADIOLIB_ERR_NONE)
    {
        if constexpr (sx127x)
            state = radio->startTransmit(data, len, addr);
        else
            state = radio->startTransmit(data, len, addr, txIrqArmed);
    }
    // RadioLib needs some ms to load the frame. After a reset in that time the PA is
    // on with the wrong settings: the caller ends that at once.
    if (state == RADIOLIB_ERR_NONE)
        state = settingsKept<T>(module);
    checkTxDoneOnStop = txIrqArmed;
    return state;
}

// The transmit() of RadioLib moves the RF switch before it turns the PA off.
template <typename T>
int16_t RadioHal<T>::transmit(uint8_t *data, size_t len, uint32_t limitMs, bool &sent)
{
    int16_t state = radio->standby();
    if (state != RADIOLIB_ERR_NONE)
        return state;
    state = startTransmit(data, len);
    if (state != RADIOLIB_ERR_NONE)
        return state;
    const uint32_t start = millis();
    for (;;)
    {
        const bool late = millis() - start > limitMs;
        if (pinHigh(module.getIrq()))
        {
            sent = true;
            return finishTransmit();
        }
        if (late)
            return RADIOLIB_ERR_TX_TIMEOUT;
        // A frame can take seconds. yield() does not let the idle task run, whose
        // watchdog then restarts the board with the PA on.
        delay(1);
    }
}

template <typename T>
bool RadioHal<T>::transmitDone()
{
    return pinHigh(module.getIrq());
}

template <typename T>
int16_t RadioHal<T>::finishTransmit(bool *sent)
{
    const int16_t state = stopPa();
    // The frame may finish during either BUSY wait. Sample the latched pin
    // before clearing the IRQ, even when standby could not be confirmed.
    if (checkTxDoneOnStop && sent && !*sent && transmitDone())
        *sent = true;
    // If standby failed the frame can still finish before the next setup.
    if (state == RADIOLIB_ERR_NONE)
    {
        checkTxDoneOnStop = false;
        radio->finishTransmit(); // Clears the interrupt and moves the switch.
    }
    return state;
}

template <typename T>
bool RadioHal<T>::release(bool responds, bool &sent)
{
    // An SX127x has no BUSY pin. RadioLib would wait for a second in each command.
    const auto stuck = [&] {
        const uint32_t start = millis();
        while (!sx127x && pinHigh(module.getGpio()))
        {
            if (millis() - start >= releaseBusyMs)
                return true;
            delay(1);
        }
        return false;
    };
    module.spiConfig.timeout = releaseBusyMs;
    if (responds && !stuck() && finishTransmit(&sent) == RADIOLIB_ERR_NONE && !stuck())
        return true;
    if constexpr (sx127x)
        radio->reset();
    else
    {
        // Sample the old driver's pin immediately before reset, with the
        // switch still in TX. A stale RX_DONE never armed this check.
        if (checkTxDoneOnStop && transmitDone())
            sent = true;
        radio->reset(false);
        checkTxDoneOnStop = false;
    }
    module.setRfSwitchState(Module::MODE_IDLE);
    return false;
}

template <typename T>
int16_t RadioHal<T>::checkReceiver()
{
    constexpr uint8_t tuning = 4, receiving = 5; // The same in every family.
    uint8_t status = 0, mode;
    if constexpr (sx127x)
    {
        status = module.SPIgetRegValue(RADIOLIB_SX127X_REG_OP_MODE);
        mode = status & 7;
        if (mode == tuning) // Shown at times in FSK although it receives.
            mode = receiving;
    }
    else
    {
        if (pinHigh(module.getGpio())) // Never BUSY in receive mode: do not wait for it.
            return RADIOLIB_ERR_SPI_CMD_TIMEOUT;
        module.SPIreadStream(RADIOLIB_SX126X_CMD_GET_STATUS, &status, 1);
        mode = chipMode<T>(status);
    }
    if (status == 0x00 || status == 0xFF)
        return RADIOLIB_ERR_CHIP_NOT_FOUND;
    return mode == receiving ? RADIOLIB_ERR_NONE : RADIOLIB_ERR_SPI_CMD_FAILED;
}

template <typename T>
fw::radio::Reception RadioHal<T>::reception()
{
    using fw::radio::Reception;
    bool header, preamble;
    if constexpr (sx127x)
    {
        // Signal detected, synchronized and header valid of RegModemStat. Its
        // "RX on-going" bit is set for as long as the receiver runs.
        const uint8_t status = radio->getModemStatus();
        header = status & 0x08;
        preamble = status & 0x03;
    }
    else if constexpr (isSX128x<T>)
    {
        const uint16_t irq = radio->getIrqStatus();
        header = irq & RADIOLIB_SX128X_IRQ_HEADER_VALID;
        preamble = irq & RADIOLIB_SX128X_IRQ_PREAMBLE_DETECTED;
    }
    else
    {
        const uint16_t irq = radio->getIrqStatus();
        header = irq & RADIOLIB_SX126X_IRQ_HEADER_VALID;
        preamble = irq & RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED;
    }
    return header ? Reception::Header : preamble ? Reception::Preamble : Reception::None;
}

template <typename T>
void RadioHal<T>::clearReception()
{
    if constexpr (isSX128x<T>)
    {
        constexpr uint16_t flags = RADIOLIB_SX128X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX128X_IRQ_HEADER_VALID;
        uint8_t data[] = {static_cast<uint8_t>(flags >> 8), static_cast<uint8_t>(flags & 0xFF)};
        module.SPIwriteStream(RADIOLIB_SX128X_CMD_CLEAR_IRQ_STATUS, data, 2);
    }
    else if constexpr (!sx127x)
    {
        constexpr uint16_t flags = RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID;
        uint8_t data[] = {static_cast<uint8_t>(flags >> 8), static_cast<uint8_t>(flags & 0xFF)};
        module.SPIwriteStream(RADIOLIB_SX126X_CMD_CLEAR_IRQ_STATUS, data, 2);
    }
}

template <typename T>
uint8_t RadioHal<T>::rxCodingRate()
{
    uint8_t field = 0;
    if constexpr (sx127x)
        field = radio->getModemStatus() >> 5;
    else if constexpr (!isSX128x<T>)
    {
        // Register 0x0749, bits 6:4, as SX126x::getLoRaRxHeaderInfo() of later
        // RadioLib releases reads it. After a header error it is of an earlier frame.
        if (!(radio->getIrqStatus() & RADIOLIB_SX126X_IRQ_HEADER_ERR))
            field = (module.SPIreadRegister(0x0749) >> 4) & 0x07;
    }
    return fw::radio::headerCodingRate(field);
}

// The bodies above are only in this file.
template class RadioHal<SX1272>;
template class RadioHal<SX1273>;
template class RadioHal<SX1276>;
template class RadioHal<SX1278>;
template class RadioHal<SX1279>;
template class RadioHal<SX1262>;
template class RadioHal<SX1268>;
template class RadioHal<SX1280>;
template class RadioHal<SX1281>;
template class RadioHal<SX1282>;
