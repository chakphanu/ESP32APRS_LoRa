#include "RadioInternal.hpp"

// Sets the driver of either radio up from the configuration.

// The settings that only the driver setup needs. RadioSettings has the others.
// Both radios share the bus pins of RF1.
struct RadioSetup
{
    int8_t nss, dio0, reset, rxEn, txEn;
    float freq;
    int32_t freqOffset;
    float br;
    uint8_t sf, cr, sync;
    int8_t power;
    uint8_t preamble, shaping, encoding;
};

// The codes that tell of a chip which is not there. Every other code can come
// from one that is, and a station may work in spite of it:
// - INVALID_*: the chip answered, RadioLib refused a setting such as the power.
// - SPI_CMD_TIMEOUT, _INVALID, _FAILED: mostly the status of an SX126x or SX128x
//   for the command before, for example a TCXO voltage on a board with a crystal.
// - UNKNOWN, WRONG_MODEM: a register was read with an unexpected value.
static bool chipLost(int16_t code)
{
    return code == RADIOLIB_ERR_CHIP_NOT_FOUND    // No answer, or only 0x00 or 0xFF.
        || code == RADIOLIB_ERR_SPI_WRITE_FAILED; // See confirmed(): a register did not read back twice.
}

bool chipUsable(const RadioPort &port, int16_t code)
{
    if (code == RADIOLIB_ERR_NONE)
        return true;
    if (chipLost(code))
    {
        port.link.fail(millis(), code);
        return false;
    }
    port.link.note(code);
    return true;
}

// Asks an SX126x or SX128x that failed for a sign of life. RadioLib would search
// a silent one for 10 s or more, which stops the poll and the other radio. Like
// RadioLib this takes a constant 0x00 or 0xFF for a missing chip.
static bool chipAnswers(const RadioSetup &s)
{
    constexpr uint32_t limitMs = 20;
    constexpr uint8_t getStatus = 0xC0;
    digitalWrite(s.nss, HIGH);
    if (s.dio0 >= 0)
        pinMode(s.dio0, INPUT);
    if (s.reset >= 0)
    {
        pinMode(s.reset, OUTPUT);
        digitalWrite(s.reset, LOW);
        delay(1);
        digitalWrite(s.reset, HIGH);
    }
    const uint32_t start = millis();
    do
    {
        if (s.dio0 < 0 || !digitalRead(s.dio0)) // BUSY is low.
        {
            spi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
            digitalWrite(s.nss, LOW);
            spi.transfer(getStatus);
            const uint8_t answer = spi.transfer(0);
            digitalWrite(s.nss, HIGH);
            spi.endTransaction();
            if (answer != 0x00 && answer != 0xFF)
                return true;
        }
        delay(1);
    } while (millis() - start < limitMs);
    return false;
}

// The caller has captured port.settings from *cfg.
static bool initRadio(const RadioPort &port, const RadioSetup &s, const Configuration *cfg)
{
    const fw::radio::RadioSettings &settings = port.settings;
    // RadioLib searches a silent SX127x for only about 160 ms, and it alone knows
    // the reset level of each model, so those are not asked first.
    const bool askFirst = port.link.state() == fw::radio::LinkState::Failed && !RadioSlot::isSX127x(settings.type);
    int16_t state = RADIOLIB_ERR_NONE;

    port.stop();
    const bool useFifo = settings.enabled && RadioSlot::usesFifo(settings.type, settings.mode, settings.dio1);
    if (!useFifo && port.fifoTask != nullptr)
    {
        vTaskDelete(port.fifoTask);
        port.fifoTask = nullptr;
    }
    if (!settings.enabled)
    {
        if (port.hal)
            port.hal->sleep();
        port.slot.clear();
        port.hal = nullptr;
        return true;
    }

    pinMode(s.nss, OUTPUT);
    spi.begin(cfg->rf_sclk_gpio, cfg->rf_miso_gpio, cfg->rf_mosi_gpio);
    IRadioHal *hal = port.slot.configure(spi, settings.type, useFifo, s.nss, s.dio0, s.reset, settings.dio1);
    port.hal = hal;

    if (s.rxEn != -1 || s.txEn != -1)
    {
        hal->setRfSwitchPins(s.rxEn, s.txEn);
        log_d("setRfSwitchPins(RxEn->GPIO %d, TxEn->GPIO %d)", s.rxEn, s.txEn);
    }

    log_d("[%d] Begin... ", settings.type);
    if (askFirst && !chipAnswers(s))
        state = RADIOLIB_ERR_CHIP_NOT_FOUND;
    else if ((settings.type == RF_SX1231) || (settings.type == RF_SX1233) || (settings.mode == RF_MODE_G3RUH) || (settings.mode == RF_MODE_AIS) || (settings.mode == RF_MODE_GFSK))
    {
        state = confirmed([&] {
            return hal->beginFSK(s.freq + (s.freqOffset / 1000000.0), s.br, s.br * 0.25f, settings.bandwidthKhz, s.power, s.preamble, false, RF_TCXO_VOLTAGE);
        });
        log_d("RF%u FSK begin, code %d", port.channel, state);
    }
    else
    {
        state = confirmed([&] {
            return hal->begin(s.freq + (s.freqOffset / 1000000.0), settings.bandwidthKhz, s.sf, s.cr, s.sync, s.power, s.preamble, 1, RF_TCXO_VOLTAGE);
        });
        log_d("RF%u LoRa begin, code %d", port.channel, state);
    }
    // After a refused setting the rest is still set and the receiver started.
    if (!chipUsable(port, state))
        return false;

    if (settings.mode == RF_MODE_G3RUH || settings.mode == RF_MODE_GFSK)
    {
        if (settings.mode == RF_MODE_G3RUH)
        {
            uint8_t syncWord[] = {0xd9};
            hal->setSyncWord(syncWord, sizeof(syncWord));
            hal->setCRC(0);
        }
        else
        {
            uint8_t syncWordRX[] = {0x84, 0xB5, 0x12, 0xAD};
            hal->setSyncWord(syncWordRX, 4);
        }
        hal->setDataShaping(s.shaping);
        hal->setEncoding(s.encoding);
        if (RadioSlot::isSX127x(settings.type))
        {
            if (useFifo)
            { // Use DIO1 pin connected for fifo interrupt
                if (port.fifoTask == NULL)
                {
                    xTaskCreatePinnedToCore(
                        port.fifoWorker,   /* Function to implement the task */
                        port.fifoTaskName, /* Name of the task */
                        2048,           /* Stack size in words */
                        NULL,           /* Task input parameter */
                        5,              /* Priority of the task */
                        &port.fifoTask,    /* Task handle. */
                        0);             /* Core where the task should run */
                }
                hal->setFifoFullAction(port.onFifo);
                if (port.onFifoTxDone)
                    port.slot.attachFifoTxDone(*hal, s.dio0, port.onFifoTxDone);
                hal->fixedPacketLengthMode(0);
            }
            else
            {
                hal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK);
                hal->setDio0Action(port.onPacket);
            }
        }
        else if (RadioSlot::isSX126x(settings.type))
        {
            hal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH);
            hal->setDio0Action(port.onPacket);
        }
    }
    else if (settings.mode == RF_MODE_AIS)
    {
        uint8_t syncWord[] = {0xcc, 0xcc};
        hal->setSyncWord(syncWord, 2);
        hal->setCRC(0);
        hal->setDataShaping(s.shaping);
        hal->setEncoding(s.encoding);
        if (RadioSlot::isSX126x(settings.type))
            hal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH);
        else
            hal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK);
        hal->setDio0Action(port.onPacket);
    }
    else
    {
        hal->setDio0Action(port.onPacket);
    }

    hal->setCurrentLimit(RadioSlot::isSX127x(settings.type) ? 140 : port.sx126xCurrentLimit);
    hal->setOutputPower(s.power);
    port.rearm();
    hal->setRxBoostedGainMode(settings.rxBoost);
    return state == RADIOLIB_ERR_NONE && port.link.state() == fw::radio::LinkState::Listening;
}

bool APRS_init(Configuration *cfg)
{
    RadioLock lock(radioMutex);
    RadioLock fifoGuard(fifoMutex);
    captureRf1Settings(*cfg);
    const RadioSetup setup{cfg->rf_nss_gpio, cfg->rf_dio0_gpio, cfg->rf_reset_gpio,
                           cfg->rf_rx_gpio, cfg->rf_tx_gpio, cfg->rf_freq, cfg->rf_freq_offset,
                           cfg->rf_br, cfg->rf_sf, cfg->rf_cr, cfg->rf_sync, cfg->rf_power,
                           cfg->rf_preamable, cfg->rf_shaping, cfg->rf_encoding};
    const bool ret = initRadio(rf1Port, setup, cfg);
    if (!ax25_stateTx)
        ax25_init(&AX25, aprs_rf_callback);
    return ret;
}

#ifdef RF2
bool APRS_init2(Configuration *cfg)
{
    RadioLock lock(radioMutex);
    if (rf2TxActive)
        return false;
    RadioLock fifoGuard(fifoMutex);
    captureRf2Settings(*cfg);
    const RadioSetup setup{cfg->rf1_nss_gpio, cfg->rf1_dio0_gpio, cfg->rf1_reset_gpio,
                           cfg->rf1_rx_gpio, cfg->rf1_tx_gpio, cfg->rf1_freq, cfg->rf1_freq_offset,
                           cfg->rf1_br, cfg->rf1_sf, cfg->rf1_cr, cfg->rf1_sync, cfg->rf1_power,
                           cfg->rf1_preamable, cfg->rf1_shaping, cfg->rf1_encoding};
    const bool ret = initRadio(rf2Port, setup, cfg);
    if (!ax25_stateTx)
        ax25_init(&AX25, aprs_rf_callback);
    return ret;
}
#endif
