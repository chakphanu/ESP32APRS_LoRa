#include "radio_internal.h"
#include "../../include/board/profile.h"

// Sets the driver of either radio up from the configuration.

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

// Ends a setup. The poll repeats it after retryWaitMs().
static bool setupFailed(const RadioPort &port, int16_t code)
{
    port.link.fail(millis(), code);
    return false;
}

// Asks an SX126x or SX128x for a sign of life. RadioLib would search
// a silent one for 10 s or more, which stops the poll and the other radio. Like
// RadioLib this takes a constant 0x00 or 0xFF for a missing chip.
static bool chipAnswers(const fw::radio::RadioSettings &s)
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
    else
    {
        // A chip that sleeps holds BUSY high until NSS falls.
        spi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
        digitalWrite(s.nss, LOW);
        delay(1);
        digitalWrite(s.nss, HIGH);
        spi.endTransaction();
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

static void removeDriver(const RadioPort &port)
{
    if (port.hal)
        port.hal->sleep();
    port.slot.clear();
    port.hal = nullptr;
}

// The previous chip can finish a frame between the failed standby and
// this setup. Settle its retry before the new driver can take the slot.
static bool releaseDriver(const RadioPort &port, bool responds)
{
    if (!port.hal)
        return true;
    bool sent = false;
    const bool stopped = port.hal->release(responds, sent);
    if (sent)
        port.finishRetry();
    return stopped;
}

void putToSleep(const RadioPort &port)
{
    const bool failed = port.link.state() == fw::radio::LinkState::Failed;
    port.stop();
    if (!releaseDriver(port, !failed) && !failed)
        port.link.note(RADIOLIB_ERR_SPI_CMD_TIMEOUT);
    removeDriver(port);
}

static bool initRadio(const RadioPort &port)
{
    const fw::radio::RadioSettings &settings = port.settings;
    const bool failed = port.link.state() == fw::radio::LinkState::Failed;
    port.stop();
    // With the pins of the old driver, before new ones are configured.
    releaseDriver(port, !failed);
    const bool useFifo = settings.enabled && RadioSlot::usesFifo(settings.type, settings.mode, settings.dio1);
    if (!useFifo && port.fifoTask != nullptr)
    {
        vTaskDelete(port.fifoTask);
        port.fifoTask = nullptr;
    }
    if (!settings.enabled)
    {
        removeDriver(port);
        port.link.switchedOff();
        return true;
    }

    pinMode(settings.nss, OUTPUT);
    spi.begin(settings.sclk, settings.miso, settings.mosi);
    IRadioHal *hal = port.slot.configure(spi, settings.type, useFifo, settings.nss, settings.dio0, settings.reset, settings.dio1);
    port.hal = hal;

    if (settings.rxEn != -1 || settings.txEn != -1)
    {
        hal->setRfSwitchPins(settings.rxEn, settings.txEn);
        log_d("setRfSwitchPins(RxEn->GPIO %d, TxEn->GPIO %d)", settings.rxEn, settings.txEn);
    }

    log_d("[%d] Begin... ", settings.type);
    // A chip that is slow to start is found by the next setups. RadioLib searches a
    // silent SX127x for only about 160 ms, and it alone knows the reset level of each
    // model, so those are not asked first.
    if (!RadioSlot::isSX127x(settings.type) && !chipAnswers(settings))
        return setupFailed(port, RADIOLIB_ERR_CHIP_NOT_FOUND);
    const bool fsk = (settings.type == RF_SX1231) || (settings.type == RF_SX1233) || (settings.mode == RF_MODE_G3RUH) || (settings.mode == RF_MODE_AIS) || (settings.mode == RF_MODE_GFSK);
    // AIS is only received, which does not use this length.
    const bool fskTx = settings.mode == RF_MODE_G3RUH || settings.mode == RF_MODE_GFSK;
    const uint8_t preamble = fskTx ? fw::radio::fskPreambleBits(settings.preamble, RadioSlot::isSX128x(settings.type)) : settings.preamble;
    const auto begin = [&](int8_t dBm) -> int16_t {
        const float tcxo = fw::board::profile.radio[port.channel - 1].tcxo;
        const float freq = settings.freq + (settings.freqOffset / 1000000.0);
        const auto once = [&]() -> int16_t {
            return fsk ? hal->beginFSK(freq, settings.br, settings.br * 0.25f, settings.bandwidthKhz, dBm, preamble, false, tcxo)
                       : hal->begin(freq, settings.bandwidthKhz, settings.sf, settings.cr, settings.sync, dBm, preamble, 1, tcxo);
        };
        int16_t code = once();
        // One bad status looks like a missing chip. Do not search that one again.
        if (code == RADIOLIB_ERR_CHIP_NOT_FOUND ? !RadioSlot::isSX127x(settings.type) && chipAnswers(settings) : mayPass(code))
            code = once();
        log_d("RF%u %s begin %d dBm, code %d", port.channel, fsk ? "FSK" : "LoRa", dBm, code);
        return code;
    };
    // RadioLib stops at the first error, so only a begin without one has set the
    // frequency, the modulation and, on a T-Beam 1W, the PA ramp. A refused power
    // must not cost the receiver: begin again with one that every chip takes.
    int8_t power = settings.power;
    int16_t state = begin(power);
    const bool powerRefused = state == RADIOLIB_ERR_INVALID_OUTPUT_POWER;
    bool receiveOnly = false;
    if (powerRefused)
    {
        port.link.note(state);
        // Go down to the next power that the chip has, never up. An SX127x gives at
        // most 20 dBm, and an SX1276 to SX1279 has nothing between 17 and 20. Any
        // other power would be one that nobody chose: do not transmit.
        const bool lower = RadioSlot::isSX127x(settings.type) && settings.power > 17;
        power = !lower ? 10 : settings.power > 20 ? 20 : 17;
        receiveOnly = !lower;
        state = begin(power);
    }
    if (state != RADIOLIB_ERR_NONE)
        return setupFailed(port, state);
    // The first refusal that forbids to transmit.
    int16_t refusal = receiveOnly ? RADIOLIB_ERR_INVALID_OUTPUT_POWER : RADIOLIB_ERR_NONE;
    // forTx: a frame on air depends on it. The radio must not transmit with anything
    // else than the configuration, so a refusal leaves it a receiver. The other
    // settings are only reported; each transmit sets its own packet length. A chip
    // that does not obey twice is a failure, whatever it was asked for, and is asked
    // no more: it could hold the poll for a second each time.
    int16_t lost = RADIOLIB_ERR_NONE;
    const auto set = [&](bool forTx, auto call) {
        if (lost != RADIOLIB_ERR_NONE)
            return;
        const int16_t code = confirmed(call);
        if (code == RADIOLIB_ERR_NONE)
            return;
        if (chipLost(code))
            lost = code;
        else
            port.link.note(code);
        if (forTx && refusal == RADIOLIB_ERR_NONE)
            refusal = code;
    };
    if (!fsk)
    {
        port.link.cadGate().setScanLimit(fw::radio::cadScanLimitMs(settings.sf, settings.bandwidthKhz));
        port.link.rxHold().setLimits(
            fw::radio::rxHeaderLimitMs(settings.sf, settings.bandwidthKhz, settings.preamble),
            fw::radio::rxFrameLimitMs(settings.sf, settings.bandwidthKhz, settings.preamble));
    }

    if (settings.mode == RF_MODE_G3RUH || settings.mode == RF_MODE_GFSK)
    {
        if (settings.mode == RF_MODE_G3RUH)
        {
            uint8_t syncWord[] = {0xd9};
            set(true, [&] { return hal->setSyncWord(syncWord, sizeof(syncWord)); });
            set(true, [&] { return hal->setCRC(0); });
        }
        else
        {
            uint8_t syncWordRX[] = {0x84, 0xB5, 0x12, 0xAD};
            set(true, [&] { return hal->setSyncWord(syncWordRX, 4); });
            // Match transmitGfsk from the first receive, before this radio has sent.
            if (RadioSlot::isSX126x(settings.type))
                set(true, [&] { return hal->setCRC(1); });
        }
        set(true, [&] { return hal->setDataShaping(settings.shaping); });
        set(true, [&] { return hal->setEncoding(settings.encoding); });
        if (RadioSlot::isSX127x(settings.type))
        {
            if (useFifo)
            { // Use DIO1 pin connected for fifo interrupt
                // Without its worker the receiver could not be read or released.
                if (port.fifoTask == NULL &&
                    xTaskCreatePinnedToCore(
                        port.fifoWorker,   /* Function to implement the task */
                        port.fifoTaskName, /* Name of the task */
                        2048,              /* Stack size in bytes */
                        NULL,              /* Task input parameter */
                        5,                 /* Priority of the task */
                        &port.fifoTask,    /* Task handle. */
                        0) != pdPASS)      /* Core where the task should run */
                    return setupFailed(port, RADIOLIB_ERR_MEMORY_ALLOCATION_FAILED);
                hal->setFifoFullAction(port.onFifo);
                if (port.onFifoTxDone)
                    port.slot.attachFifoTxDone(*hal, settings.dio0, port.onFifoTxDone);
                set(false, [&] { return hal->fixedPacketLengthMode(0); });
            }
            else
            {
                set(false, [&] { return hal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK); });
                hal->setDio0Action(port.onPacket);
            }
        }
        else if (RadioSlot::isSX126x(settings.type))
        {
            set(false, [&] { return hal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH); });
            hal->setDio0Action(port.onPacket);
        }
    }
    else if (settings.mode == RF_MODE_AIS)
    {
        uint8_t syncWord[] = {0xcc, 0xcc};
        set(true, [&] { return hal->setSyncWord(syncWord, 2); });
        set(true, [&] { return hal->setCRC(0); });
        set(true, [&] { return hal->setDataShaping(settings.shaping); });
        set(true, [&] { return hal->setEncoding(settings.encoding); });
        if (RadioSlot::isSX126x(settings.type))
            set(false, [&] { return hal->fixedPacketLengthMode(RADIOLIB_SX126X_MAX_PACKET_LENGTH); });
        else
            set(false, [&] { return hal->fixedPacketLengthMode(RADIOLIB_SX127X_MAX_PACKET_LENGTH_FSK); });
        hal->setDio0Action(port.onPacket);
    }
    else
    {
        hal->setDio0Action(port.onPacket);
    }

    // Without its own limit the PA keeps the one of begin().
    set(false, [&] { return hal->setCurrentLimit(RadioSlot::isSX127x(settings.type) ? 140 : port.sx126xCurrentLimit); });
    set(true, [&] { return hal->setOutputPower(power); });
    if (lost != RADIOLIB_ERR_NONE)
        return setupFailed(port, lost);
    port.link.setReceiveOnly(refusal);
    port.rearm();
    const int16_t boosted = confirmed([&] { return hal->setRxBoostedGainMode(settings.rxBoost); });
    if (boosted != RADIOLIB_ERR_NONE)
        port.link.note(boosted); // The radio works with either gain.
    return !powerRefused && refusal == RADIOLIB_ERR_NONE && port.link.state() == fw::radio::LinkState::Listening;
}

bool setUp(const RadioPort &port)
{
    if (port.txActive && *port.txActive)
        return false;
    RadioLock fifoGuard(fifoMutex);
    const bool ret = initRadio(port);
    if (!ax25_stateTx)
        ax25_reset_context(&AX25, aprs_rf_callback);
    return ret;
}

// New settings in a rest: the chip still has the others, so it is set up again after it.
static bool setUpAfterRest(const RadioPort &port)
{
    port.link.close(millis());
    return false;
}

bool APRS_init(uint8_t channel, const fw::radio::RadioSettings &settings)
{
    RadioLock lock(radioMutex);
    if (channel < 1 || channel > radioCount)
        return false;
    const RadioPort &port = *radioPorts[channel - 1];
    if (port.txActive && *port.txActive)
        return false;
    RadioLock fifoGuard(fifoMutex);
    port.capture(settings);
    return APRS_radioResting() ? setUpAfterRest(port) : setUp(port);
}

bool APRS_txUnderWay(uint8_t channel)
{
    if (APRS_radioStatus(channel).state == fw::radio::LinkState::Failed)
        return false;
    if constexpr (radioCount > 1)
    {
        if (channel == 2)
            return APRS_rf2TxBusy();
    }
    return ax25_stateTx;
}

fw::radio::RadioStatus APRS_radioStatus(uint8_t channel)
{
    if (channel >= 1 && channel <= radioCount)
        return radioPorts[channel - 1]->link.status();
    return {};
}
