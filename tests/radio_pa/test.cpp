// PA safety at the level of pins and SPI: the real RadioLib and the real driver
// on simulated chips. At every moment, also after one fault at any SPI transfer:
// - the LNA is never on while the PA is on,
// - no pin of the RF switch moves while the PA is on,
// - the switch, and on a T-Beam 1W also the PA ramp, are set before the PA is on,
// - the poll task blocks often enough for the idle task and its watchdog.
#include "Arduino.h"
#include <RadioLib.h>
#include "WiFiClient.h"
#include "LibAPRSesp.h"
#include "config.h"
#include "radio/chip_settings.h"
#include "radio/rx_info.h"
#include "app/statistics.h"
#include <map>
#include <set>
#include <sys/wait.h>
#include <unistd.h>
#include "LibAPRS.cpp"
#include "radio_receive.cpp"
#include "radio_rf1.cpp"
#ifdef RF2
#include "radio_rf2.cpp"
#endif
#include "radio_init.cpp"

// Declared but never defined in production; the host linker needs it.
bool IRadioHal::fifoGet(volatile uint8_t *, int, volatile int *) { return false; }

Configuration config;
statusType status{};
WiFiClient aprsClient;
int taskId = 0;
SPIClass SPI;

static uint64_t now = 1000000; // us
static std::map<int, int> level;
static std::map<int, void (*)()> handlers;
static bool trace = false;
#define TRACE(...) (trace ? (printf("%11.3f ", now / 1000.0), printf(__VA_ARGS__), puts("")) : 0)

[[noreturn]] static void unsafe(const char *what, int pin)
{
    printf("  %s (pin %d) at %.3f ms\n", what, pin, now / 1000.0);
    fflush(stdout);
    _Exit(1);
}

// The wiring of one radio does not change with the configuration.
struct Wiring
{
    int cs, irq, busy, reset, lna, txen;
};

// One fault at one transfer on the bus, counted over both chips.
enum class Fault { None, BadStatus, NoAnswer, Ignored, SlowBusy, WrongData };
static const char *const faultNames[] = {"none", "failed status", "status 0x00", "command ignored", "BUSY for 1.2 s",
                                          "0x01 instead of the data"};
static Fault fault = Fault::None;
static uint64_t faultAt = 0, transfers = 0;

struct Chip
{
    const Wiring wiring;
    bool paOn = false;
    uint64_t resetAt = 0;    // The supply fails at this moment.
    uint64_t offUs = 0, offUntil = 0; // How long, and when it is back.
    uint64_t lostAt = 0, bareAt = 0;
    uint64_t endedAt = 0, unreadUs = 0; // The end of a frame, and its age at the loss.
    uint64_t arrivesAt = 0; // The end of a frame from another station.
    unsigned resets = 0;
    uint64_t txUs = 20000, doneAt = 0;
    uint64_t onSince = 0, lastAirUs = 0;
    unsigned frames = 0; // Started.
    unsigned sent = 0;   // To the end.
    Fault current = Fault::None;
    std::vector<uint8_t> in;

    explicit Chip(const Wiring &w) : wiring(w) {}
    virtual ~Chip() = default;
    virtual void reset() = 0;
    virtual void finished() = 0; // The chip has sent the frame.
    virtual uint8_t answer(uint8_t value) = 0;
    virtual void execute() = 0;
    virtual bool busy() const { return false; }
    virtual void arrives() {}
    virtual void wake() {}
    virtual bool receives() const = 0;
    virtual bool asleep() const = 0;
    virtual bool hasFrequency() const = 0; // Of a setup since the last reset.

    void setPa(bool on)
    {
        if (on == paOn)
            return;
        TRACE("cs %d PA %s", wiring.cs, on ? "on" : "off");
        paOn = on;
        lastAirUs = now - onSince;
        if (!on && std::exchange(bareAt, 0) && lastAirUs > 8000)
            unsafe("the PA stays on without the settings", 0);
        onSince = now;
        if (!on)
            return;
        ++frames;
        if (wiring.lna >= 0 && level[wiring.lna])
            unsafe("PA on while the LNA is on", wiring.lna);
        if (wiring.txen >= 0 && !level[wiring.txen])
            unsafe("PA on before the switch is at TX", wiring.txen);
        if (!hasFrequency())
            notReady("PA on without a frequency", 0);
    }
    // The supply can fail while RadioLib loads the frame. Then the driver must see
    // it right after the start.
    void notReady(const char *what, int pin)
    {
        if (!lostAt || now - lostAt > 20000)
            unsafe(what, pin);
        bareAt = now;
    }
    void setIrq(bool on)
    {
        const int before = std::exchange(level[wiring.irq], on);
        if (on && !before && handlers[wiring.irq])
            handlers[wiring.irq]();
    }
    void select()
    {
        in.clear();
        current = ++transfers == faultAt ? fault : Fault::None;
        if (current != Fault::None)
            TRACE("fault");
        if (powered())
            wake();
    }
    bool powered() const { return now >= offUntil; }
    void release()
    {
        if (!in.empty() && powered())
            execute();
        in.clear();
    }
};

// An SX126x, or an SX128x: that one has other numbers for some commands and
// another place for the fields of the status.
struct StreamChip : Chip
{
    const bool sx128x;
    enum Mode { Sleep = 0, Rc = 2, Rx = 5, Tx = 6, Cad = 7 } mode = Rc;
    std::vector<uint8_t> registers = std::vector<uint8_t>(65536);
    uint8_t packetType = 0, commandStatus = 1, ramp = 0;
    uint16_t irq = 0, irqMask = 0, dioMask = 0;
    bool dio2 = false, refusesStandby = false, frequency = false;
    bool hangsAfterTx = false, hangs = false; // Only answers again after a reset.
    // BUSY stays high after this many further commands, until a reset or for good.
    int stuckAfter = -1;
    bool stuck = false, stuckForGood = false;
    int stickAfterCommand = -1;
    bool stickOnNextLow = false;
    // The receiver goes to standby after a frame or a header error, except in
    // continuous mode: then the next frame follows the last one in the buffer.
    bool continuous = false;
    uint8_t buffer[256] = {}, writeAt = 0, rxLength = 0, rxStart = 0;
    bool waking = false; // By the falling edge of NSS. It misses the command that follows.
    bool lateFrame = false; // RX_DONE comes with the next packet parameters.
    uint64_t busyUntil = 0, startsAt = 0; // After power-on BUSY is high for some ms.

    const char *const version;

    StreamChip(const Wiring &w, uint8_t type)
        : Chip(w), sx128x(RadioSlot::isSX128x(type)), version(type == RF_SX1268 ? "SX1268 V2D 2D02" : "SX1261 V2D 2D02") { reset(); }
    // The number of the command in an SX126x.
    uint8_t command() const
    {
        static const std::map<uint8_t, uint8_t> numbers{{0x8D, 0x08}, {0x97, 0x02}, {0x15, 0x12}, {0x03, 0x11},
                                                        {0x19, 0x1D}, {0x18, 0x0D}, {0x1D, 0x14}, {0x9D, 0x00},
                                                        {0x17, 0x13}, {0x1B, 0x1E}};
        const auto found = numbers.find(in[0]);
        return sx128x && found != numbers.end() ? found->second : in[0];
    }
    uint8_t statusByte(uint8_t result) const { return sx128x ? mode << 5 | result << 2 : mode << 4 | result << 1; }
    void enter(Mode next)
    {
        mode = next;
        if (next != Tx)
            doneAt = 0;
        setPa(next == Tx);
    }
    void reset() override
    {
        enter(Rc);
        std::fill(registers.begin(), registers.end(), 0);
        memcpy(&registers[0x320], version, 16);
        registers[0x8e7] = 0x38;
        packetType = ramp = 0;
        commandStatus = 1;
        irq = irqMask = dioMask = 0;
        dio2 = frequency = hangs = false;
        stuck = stuck && stuckForGood;
        stickOnNextLow = false;
        level[wiring.irq] = 0;
        busyUntil = now + 100;
    }
    void received(const std::string &text)
    {
        if (mode != Rx)
            return;
        rxStart = writeAt;
        rxLength = text.size();
        for (const char c : text)
            buffer[writeAt++] = c;
        endReceive(0x02);
    }
    void headerError()
    {
        if (mode == Rx)
            endReceive(0x20);
    }
    void endReceive(uint16_t flag)
    {
        if (!continuous)
            enter(Rc);
        raise(flag);
    }
    void arrives() override;
    void wake() override
    {
        waking = mode == Sleep && !stuck;
        if (!waking)
            return;
        enter(Rc);
        busyUntil = now + 3500;
    }
    void raise(uint16_t flags)
    {
        irq |= flags & irqMask;
        setIrq(irq & dioMask);
    }
    void finished() override
    {
        const bool sent = mode == Tx;
        enter(Rc);
        hangs = sent && std::exchange(hangsAfterTx, false);
        raise(sent ? 0x01 : sx128x ? 0x1000 : 0x80);
    }
    bool receives() const override { return mode == Rx && frequency; }
    bool asleep() const override { return mode == Sleep; }
    bool hasFrequency() const override { return frequency; }
    bool busy() const override { return stuck || mode == Sleep || now < busyUntil || now < startsAt; }
    uint8_t answer(uint8_t value) override
    {
        in.push_back(value);
        const size_t i = in.size() - 1;
        const uint8_t command = this->command();
        if (i == 1 || command == 0xC0)
        {
            if (current == Fault::BadStatus)
                return statusByte(5);
            if (current == Fault::NoAnswer || hangs)
                return 0;
        }
        if (i > 1 && current == Fault::WrongData)
            return 1;
        if (i > 1 && command == 0x11)
            return packetType;
        if (i > 1 && command == 0x12)
            return i == 2 ? irq >> 8 : irq;
        if (i > 1 && command == 0x13)
            return i == 2 ? rxLength : rxStart;
        if (i > 2 && command == 0x1E)
            return buffer[(in[1] + i - 3) & 0xFF];
        if (i > 3 && command == 0x1D)
            return registers[((in[1] << 8 | in[2]) + i - 4) & 0xFFFF];
        return statusByte(commandStatus);
    }
    void execute() override
    {
        const auto &a = in;
        if (stuck || now < startsAt)
            return; // It reads nothing while it is busy.
        // A chip that slept woke up and does nothing else.
        if (std::exchange(waking, false))
            return;
        busyUntil = now + (current == Fault::SlowBusy ? 1200000 : 20);
        stickOnNextLow = command() == stickAfterCommand;
        if (stuckAfter > 0 && --stuckAfter == 0)
            stuck = true;
        if (current == Fault::Ignored || (refusesStandby && a[0] == 0x80 && mode == Tx))
        {
            commandStatus = 5;
            return;
        }
        if (a[0] != 0xC0)
            commandStatus = 1;
        switch (command())
        {
        case 0x80: return enter(Rc);
        case 0x82:
            continuous = a[1] == 0xFF && a[2] == 0xFF;
            return enter(Rx);
        case 0x8F: writeAt = a[2]; return;
        case 0x84:
            if (mode != Rc) // The chip takes it from standby only.
                unsafe("sleep without standby", 0);
            return enter(Sleep);
        case 0x83:
#if defined(T_BEAM_S3_1W)
            if (ramp != RADIOLIB_SX126X_PA_RAMP_1700U)
                notReady("PA on with a short ramp", ramp);
#endif
            if (!dio2 && !sx128x)
                notReady("PA on without the switch of DIO2", 0);
            enter(Tx);
            doneAt = now + txUs;
            busyUntil = std::max(busyUntil, now + 3400);
            return;
        case 0xC5:
            enter(Cad);
            doneAt = now + 8000;
            return;
        case 0x86: frequency = true; return;
        case 0x8E: ramp = a[2]; return;
        case 0x9D: dio2 = a[1]; return;
        case 0x8C:
            if (std::exchange(lateFrame, false))
                raise(0x02);
            return;
        case 0x8A: packetType = a[1]; return;
        case 0x08:
            irqMask = a[1] << 8 | a[2];
            dioMask = a[3] << 8 | a[4];
            return;
        case 0x02:
            irq &= ~(a[1] << 8 | a[2]);
            return setIrq(irq & dioMask);
        case 0x0D:
            for (size_t i = 3; i < a.size(); i++)
                registers[((a[1] << 8 | a[2]) + i - 3) & 0xFFFF] = a[i];
            return;
        }
    }
};

struct Sx1278 : Chip
{
    uint8_t registers[128] = {};

    explicit Sx1278(const Wiring &w) : Chip(w) { reset(); }
    bool receives() const override { return (registers[1] & 7) == 5 && hasFrequency(); }
    bool asleep() const override { return (registers[1] & 7) == 0; }
    bool hasFrequency() const override { return registers[6]; }
    bool lora() const { return registers[1] & 0x80; }
    void setMode(uint8_t mode)
    {
        const bool starts = mode == 3 && (registers[1] & 7) != 3;
        registers[1] = (registers[1] & ~7) | mode;
        if (starts)
            doneAt = now + txUs;
        else if (mode != 3)
        {
            doneAt = 0;
            registers[0x3F] &= ~8; // PacketSent ends with the TX mode.
        }
        setPa(mode == 3);
        showIrq();
    }
    void showIrq()
    {
        const uint8_t mapping = registers[0x40] >> 6;
        setIrq(lora() ? mapping == 1 && (registers[0x12] & 8) : mapping == 0 && (registers[0x3F] & 8));
    }
    void reset() override
    {
        memset(registers, 0, sizeof(registers));
        registers[0x42] = 0x12;
        registers[0x0B] = 0x2B;
        setMode(1);
    }
    void finished() override
    {
        if (lora())
        {
            registers[0x12] |= 8;
            return setMode(1);
        }
        registers[0x3F] |= 8; // The carrier stays until the next mode.
        showIrq();
    }
    uint8_t answer(uint8_t value) override
    {
        in.push_back(value);
        const size_t i = in.size() - 1;
        if (i == 0 || current == Fault::NoAnswer)
            return 0;
        if (current == Fault::BadStatus)
            return 0xFF;
        if (current == Fault::WrongData)
            return 1;
        const uint8_t first = in[0] & 0x7F;
        return registers[first ? (first + i - 1) & 0x7F : 0];
    }
    void execute() override
    {
        if (!(in[0] & 0x80) || current == Fault::Ignored)
            return;
        const uint8_t first = in[0] & 0x7F;
        for (size_t i = 1; i < in.size(); i++)
        {
            const uint8_t address = first ? (first + i - 1) & 0x7F : 0;
            if (address == 0x12 || (address == 0x3F && !lora()))
                registers[address] &= ~in[i];
            else if (address == 1)
            {
                registers[1] = (registers[1] & 7) | (in[i] & ~7);
                setMode(in[i] & 7);
            }
            else if (address != 0x42)
                registers[address] = in[i];
        }
        showIrq();
    }
};

static const std::string otherFrames[] = {"\x3C\xFF\x01N1TEST>APRS:>first", "\x3C\xFF\x01N2TEST-9>APRS,WIDE1-1:>a longer second one"};
void StreamChip::arrives() { received(otherFrames[0]); }

static constexpr int sparePin = 40; // Free on every board of this test.
static std::vector<Chip *> chips;
static Chip *selected = nullptr;
static uint64_t limit = 0;

// Only a delay lets tasks of a lower priority run. On the ESP32 yield() does not.
static constexpr uint64_t awakeLimitUs = 100000;
static uint64_t lastBlock = 0;
static bool blocked = false;

static void advance(uint64_t us)
{
    const uint64_t end = now + us;
    for (;;)
    {
        uint64_t next = end;
        for (const Chip *chip : chips)
            for (const uint64_t at : {chip->doneAt, chip->resetAt, chip->arrivesAt})
                if (at)
                    next = std::min(next, std::max(now, at));
        now = next;
        for (Chip *chip : chips)
        {
            if (chip->resetAt && now >= chip->resetAt)
            {
                chip->resetAt = 0;
                chip->lostAt = now;
                chip->offUntil = now + chip->offUs;
                chip->unreadUs = now - chip->endedAt;
                chip->reset();
            }
            if (chip->arrivesAt && now >= chip->arrivesAt)
            {
                chip->arrivesAt = 0;
                chip->arrives();
            }
            if (chip->doneAt && now >= chip->doneAt)
            {
                chip->doneAt = 0;
                if (chip->paOn) // Not the end of a scan.
                {
                    ++chip->sent;
                    chip->endedAt = now;
                }
                chip->finished();
            }
        }
        if (now >= end)
            break;
    }
    if (limit && now > limit)
        unsafe("endless wait", 0);
    if (!blocked && now - lastBlock > awakeLimitUs)
        unsafe("the task did not block for too long", 0);
}

static void block(uint64_t us)
{
    blocked = true;
    advance(us);
    blocked = false;
    lastBlock = now;
}

uint32_t micros() { advance(1); return now; }
uint32_t millis() { advance(1); return now / 1000; }
void delay(unsigned long ms) { block(ms * 1000); }
void delayMicroseconds(unsigned long us) { advance(us); }
void vTaskDelay(unsigned ticks) { block(ticks * 1000); }
void yield() { advance(50); }
void pinMode(int, int) {}
void attachInterrupt(int pin, void (*handler)(), int) { handlers[pin] = handler; }
void detachInterrupt(int pin) { handlers[pin] = nullptr; }
uint8_t spiTransfer(uint8_t value)
{
    advance(4);
    return selected && selected->powered() ? selected->answer(value) : 0;
}
int digitalRead(int pin)
{
    advance(1);
    for (Chip *chip : chips)
        if (pin == chip->wiring.busy)
        {
            const bool busy = chip->powered() && chip->busy();
            // SPI completes successfully. The next BUSY sample sees a stuck chip.
            if (auto *stream = dynamic_cast<StreamChip *>(chip); stream && !busy && stream->stickOnNextLow)
            {
                stream->stickOnNextLow = false;
                stream->stuck = true;
            }
            return busy;
        }
    return level[pin];
}
void digitalWrite(int pin, int value)
{
    advance(1);
    const int before = std::exchange(level[pin], value);
    for (Chip *chip : chips)
    {
        const Wiring &w = chip->wiring;
        if (pin == w.cs && before != value)
        {
            if (value)
                chip->release();
            else
                chip->select();
            selected = value ? nullptr : chip;
        }
        if (pin == w.reset && !value)
        {
            ++chip->resets;
            chip->reset();
        }
        if ((pin == w.lna || pin == w.txen) && before != value)
        {
            TRACE("pin %d to %d", pin, value);
            if (chip->paOn)
                unsafe(pin == w.lna ? "LNA switched while the PA is on" : "TXEN switched while the PA is on", pin);
        }
    }
}
int xTaskCreatePinnedToCore(void (*)(void *), const char *, unsigned, void *, int, TaskHandle_t *, int) { return -1; }
void vTaskDelete(TaskHandle_t) {}
void LED_Status(uint8_t, uint8_t, uint8_t) {}
static std::vector<std::vector<uint8_t>> heard;
void aprs_rf_callback(const AX25FrameView &frame) { heard.emplace_back(frame.data, frame.data + frame.length); }
void aprs_tx_callback(bool) {}
void radioNoteTxQueued(bool) {}
bool radioReadSettings(uint32_t *seen, void (*apply)(const fw::radio::RadioSettings *))
{
    fw::radio::RadioSettings wanted[fw::feature::radios];
    for (uint8_t i = 0; i < fw::feature::radios; ++i)
        wanted[i] = fw::radio::chipSettings(config, i + 1);
    apply(wanted);
    ++*seen;
    return true;
}

static void configure(RadioConfig &c, const Chip &chip, uint8_t type, uint8_t mode)
{
    const Wiring &w = chip.wiring;
    const bool sx127x = RadioSlot::isSX127x(type);
    c.en = true;
    c.type = type;
    c.mode = mode;
    c.ax25 = mode != RF_MODE_LoRa;
    c.nss_gpio = w.cs;
    c.dio0_gpio = sx127x ? w.irq : w.busy;
    c.dio1_gpio = sx127x ? -1 : w.irq;
    c.reset_gpio = w.reset;
    c.rx_gpio = w.lna;
    c.tx_gpio = w.txen;
    c.freq = RadioSlot::isSX128x(type) ? 2400.3 : 433.775;
    c.freq_offset = 0;
    c.bw = mode != RF_MODE_LoRa ? 39 : RadioSlot::isSX128x(type) ? 203.125 : 125;
    c.sf = 7;
    c.cr = 5;
    c.sync = 0x12;
    c.power = 10;
    c.preamble = 8;
    c.br = RadioSlot::isSX128x(type) ? 125 : 9.6;
    c.encoding = 0;
    c.shaping = 1;
    c.rx_boost = true;
    c.cad = mode == RF_MODE_LoRa && !sx127x;
}

struct Radio
{
    Chip *chip;
    RadioConfig &config;
    void (*send)(uint8_t *, size_t, uint32_t queuedMs);
    const RadioPort &port;
    uint8_t type;
};
static std::vector<Radio> radios;

static bool setUpRadio(const Radio &radio)
{
    return APRS_init(radio.port.channel, fw::radio::chipSettings(config, radio.port.channel));
}

static void passes(unsigned count)
{
    while (count--)
    {
        APRS_poll();
        block(10000);
    }
}

static void frame(const Radio &radio)
{
    char text[] = "N0CALL>APE32L:>test";
    radio.send(reinterpret_cast<uint8_t *>(text), strlen(text), millis());
    passes(12);
}

// The fault may hit one frame and the setup after it. Then a radio that failed is
// set up again within 30 s.
static void recovers(const Radio &radio)
{
    for (int tries = 0; tries < 3; tries++)
    {
        const unsigned before = radio.chip->frames;
        frame(radio);
        if (radio.chip->frames == before + 1 && radio.port.link.state() == fw::radio::LinkState::Listening)
            return;
        for (int i = 0; i < 32; i++)
        {
            block(1000000);
            passes(1);
        }
    }
    unsafe("the radio did not recover", 0);
}

// Every kind of setup a running radio can get, each with a frame after it.
static void session(const Radio &radio)
{
    RadioConfig &c = radio.config;
    const RadioConfig first = c;
    const auto change = [&] {
        setUpRadio(radio);
        frame(radio);
    };
    change();
    c.mode = RF_MODE_G3RUH;
    c.ax25 = true;
    c.bw = 39;
    change();
    c.mode = RF_MODE_GFSK;
    change();
    // The pins of the switch move to others and back.
    c = first;
    c.rx_gpio = sparePin;
    c.tx_gpio = -1;
    if (radio.chip->wiring.txen < 0)
        change(); // Without its TXEN a board with one must not transmit.
    else
        setUpRadio(radio);
    c = first;
    change();
    // The setup at the end of the listen window.
    block(1000000000);
    frame(radio);
    c.en = false;
    passes(3);
    c.en = true;
    passes(3);
    frame(radio);
    recovers(radio);
}

// The chips get their supply this long after the first setup begins, or never.
static uint64_t startsAfterUs = 0;
constexpr uint64_t never = 1ull << 60;
static uint64_t setupsUs = 0; // How long the setups at the start took.
static void board(uint8_t type)
{
    // pin 21 is the LNA of a T-Beam 1W. The other boards have a switch with two pins.
#if defined(T_BEAM_S3_1W)
    const Wiring first{15, 1, 38, 3, 21, -1};
#else
    const Wiring first{15, 1, 38, 3, 21, 22};
#endif
    static const Wiring second{25, 5, 6, 7, 26, 27};
    level[first.cs] = level[second.cs] = 1;
    Chip *chip = RadioSlot::isSX127x(type) ? static_cast<Chip *>(new Sx1278(first)) : new StreamChip(first, type);
    chips.push_back(chip);
    configure(config.rf, *chip, type, RF_MODE_LoRa);
    radios.push_back({chip, config.rf, APRS_sendTNC2Pkt, rf1Port, type});
#ifdef RF2
    chips.push_back(new StreamChip(second, RF_SX1268));
    configure(config.rf1, *chips[1], RF_SX1268, RF_MODE_LoRa);
    radios.push_back({chips[1], config.rf1, APRS_sendTNC2Pkt2, rf2Port, RF_SX1268});
#endif
    if (startsAfterUs)
        for (Chip *each : chips)
        {
            each->offUntil = now + startsAfterUs;
            if (auto *stream = dynamic_cast<StreamChip *>(each))
                stream->startsAt = each->offUntil + 3500;
        }
    const uint64_t start = now;
    for (const Radio &radio : radios)
        setUpRadio(radio);
    setupsUs = now - start;
}

// A chip that is slow to start at power-on is found by one of the first retries. One that
// never answers does not hold up the start, the poll or the other radio.
static void slowStart(const Radio &radio)
{
    const uint64_t supplied = radio.chip->offUntil;
    const uint64_t most = 200000 * chips.size(); // RadioLib alone searches an SX127x, for 160 ms.
    if (setupsUs > most)
        unsafe("the setup of a silent chip took too long", setupsUs / 1000);
    const uint64_t end = now + 60000000;
    while (now < end && radio.port.link.state() != fw::radio::LinkState::Listening)
    {
        const uint64_t start = now;
        APRS_poll();
        if (now - start > most)
            unsafe("a retry of a silent chip took too long", (now - start) / 1000);
        block(10000);
    }
    if (startsAfterUs == never)
    {
        if (radio.port.link.state() == fw::radio::LinkState::Listening)
            unsafe("a chip without a supply receives", 0);
        return;
    }
    // The gaps between the first five setups are 1, 2, 5 and 10 s.
    if (now > supplied + 10500000)
        unsafe("the radio was found late", (now - supplied) / 1000);
    const unsigned sent = radio.chip->sent;
    frame(radio);
    if (!radio.chip->receives() || radio.chip->sent != sent + 1)
        unsafe("a radio that started late does not work", 0);
}

// The final BUSY check is outside the SPI transfer. Keep the fault through
// both calibration attempts, or the attempt to stop an already active PA.
static void busyAfterTransfer(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    if (!chip->sx128x)
    {
        chip->stickAfterCommand = RADIOLIB_SX126X_CMD_CALIBRATE;
        const uint64_t start = now;
        if (setUpRadio(radio) || now - start > 2500000 || !chip->stuck ||
            radio.port.link.status().code != RADIOLIB_ERR_SPI_CMD_TIMEOUT)
            unsafe("calibration did not time out", 0);
        chip->stickAfterCommand = -1;
        if (!setUpRadio(radio))
            unsafe("failed to set up after a calibration timeout", 0);
    }

    chip->stickAfterCommand = RADIOLIB_SX126X_CMD_SET_TX;
    chip->txUs = 100000000; // Only a reset will stop this transmission in time.
    char text[] = "N0CALL>APE32L:>test";
    radio.send(reinterpret_cast<uint8_t *>(text), strlen(text), millis());
    const uint64_t start = now;
    passes(1);
    if (now - start > 2500000 || !chip->stuck || !chip->paOn ||
        radio.port.link.status().code != RADIOLIB_ERR_SPI_CMD_TIMEOUT)
        unsafe("SetTx did not time out with the switch held", 0);
    chip->stickAfterCommand = -1;
    chip->txUs = 20000;
    passes(12);
    if (chip->paOn || !chip->receives())
        unsafe("failed to stop the PA after the timeout", 0);
    for (const Radio &each : radios)
        recovers(each);
}

// The frame can finish during the SetTx wait or while trying to stop
// the PA. An earlier timeout with RX_DONE high must still allow a retry.
static void busyWithIrq(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    radio.config.cad = false;
    if (!setUpRadio(radio))
        unsafe("failed to disable CAD", 0);
    for (const unsigned duration : {20000u, 1500000u, 2010000u, 0u})
    {
        const bool lateRx = duration == 0;
        const unsigned before = chip->sent;
        chip->lateFrame = lateRx;
        chip->stickAfterCommand = lateRx ? RADIOLIB_SX126X_CMD_SET_PACKET_PARAMS : RADIOLIB_SX126X_CMD_SET_TX;
        chip->txUs = duration;
        char text[] = "N0CALL>APE32L:>test";
        radio.send(reinterpret_cast<uint8_t *>(text), strlen(text), millis());
        passes(1);
        if (!chip->stuck || chip->paOn || !level[chip->wiring.irq] || chip->lateFrame ||
            chip->sent != before + !lateRx || radio.port.link.status().code != RADIOLIB_ERR_SPI_CMD_TIMEOUT)
            unsafe("missing IRQ during BUSY timeout", 0);
        chip->stickAfterCommand = -1;
        chip->txUs = 20000;
        passes(12);
        if (!chip->receives() || chip->sent != before + 1 || chip->frames != chip->sent)
            unsafe("wrong retry after BUSY timeout with IRQ high", 0);
    }
}

// BUSY outlasts both command waits. At the end of poll the chip is
// still sending. During the gap before recovery it may latch TX_DONE.
static void completionBeforeReset(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip || chip->sx128x)
        return;
    RadioConfig &c = radio.config;
    c.cad = false;
    c.sf = 12;
    c.bw = 125;
    c.cr = 8;
    c.preamble = 9;
    if (!setUpRadio(radio))
        unsafe("failed to set up long frame", 0);
    char text[] = "N0CALL>APE32L:>test";
    const size_t bytes = strlen(text) + 3; // Plain LoRa prefix.
    chip->txUs = 1000 * fw::radio::loraOnAirMs(bytes, c.sf, c.bw, c.cr, c.preamble);
    for (const bool complete : {true, false})
    {
        const unsigned sent = chip->sent, frames = chip->frames;
        chip->stickAfterCommand = RADIOLIB_SX126X_CMD_SET_TX;
        radio.send(reinterpret_cast<uint8_t *>(text), strlen(text), millis());
        APRS_poll();
        if (!chip->stuck || !chip->paOn || level[chip->wiring.irq] || chip->sent != sent ||
            radio.port.link.status().code != RADIOLIB_ERR_SPI_CMD_TIMEOUT)
            unsafe("frame did not outlast standby", 0);
        // A short gap forces a reset with the frame incomplete. A normal
        // poll interval lets it finish before reset. Keep retry airtime equal.
        block(complete ? 10000 : 1000);
        if (bool(level[chip->wiring.irq]) != complete || chip->sent != sent + complete)
            unsafe("unexpected completion before reset", 0);
        chip->stickAfterCommand = -1;
        passes(300);
        if (!chip->receives() || chip->sent != sent + 1 || chip->frames != frames + (complete ? 1 : 2))
            unsafe("wrong retry at the reset boundary", 0);
    }
}

// The chip is still on air when the driver gives up.
static void overrun(const Radio &radio)
{
    radio.chip->txUs = 100000000;
    frame(radio);
    for (int i = 0; i < 60 && radio.chip->paOn; i++)
    {
        block(1000000);
        passes(1);
    }
    if (radio.chip->paOn)
        unsafe("the PA stays on", 0);
    radio.chip->txUs = 20000;
    recovers(radio);
}

// The slowest LoRa frames, and one whose end never comes.
static void longFrame(const Radio &radio)
{
    radio.config.sf = 12;
    setUpRadio(radio);
    passes(3);
    // 22 bytes, and a little more than the 10 ms that a real chip needs besides.
    const RadioConfig &c = radio.config;
    radio.chip->txUs = 1000 * (fw::radio::loraOnAirMs(22, c.sf, c.bw, c.cr, c.preamble) + 50);
    const unsigned before = radio.chip->frames;
    frame(radio);
    passes(700);
    if (radio.chip->frames != before + 1 || radio.chip->lastAirUs < radio.chip->txUs)
        unsafe("the long frame was cut", 0);
    overrun(radio);
}

// The chip takes no standby while it sends: only its reset ends that.
static void deafWhileSending(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    chip->refusesStandby = true;
    overrun(radio);
}

// The chip is lost just after the end of a frame. The frame went out: not once more.
static void hangsAfterFrame(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    passes(3);
    const unsigned sent = chip->sent, resets = chip->resets;
    chip->hangsAfterTx = true;
    frame(radio);
    for (int i = 0; i < 40; i++)
    {
        block(1000000);
        passes(1);
    }
    if (chip->sent != sent + 1 || chip->frames != chip->sent)
        unsafe("the frame did not go out once", 0);
    if (chip->resets == resets)
        unsafe("nobody noticed the lost chip", 0);
    recovers(radio);
}

// One fault in a setup must not cost a radio that works the 30 s of a lost one.
static void setupOnly(const Radio &radio)
{
    passes(2);
    if (radio.port.link.state() != fw::radio::LinkState::Listening || !radio.chip->receives())
        unsafe("the setup failed", 0);
}

// A frame ends just before the interrupt of the chip is switched to TX.
static void lateReceive(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    radio.config.cad = false; // A scan would have ended the receiver before.
    setUpRadio(radio);
    passes(3);
    chip->lateFrame = true;
    frame(radio);
    if (chip->lateFrame || chip->lastAirUs < chip->txUs)
        unsafe("the frame on air was cut", 0);
    recovers(radio);
}

// The chip loses its supply for a moment while it listens.
static void supplyCut(const Radio &radio)
{
    passes(3);
    const unsigned before = radio.chip->frames;
    radio.chip->reset();
    frame(radio); // Not with what the reset left in the chip.
    if (radio.chip->frames != before + 1)
        unsafe("the frame was not sent", 0);
    // With nothing to send the radio must notice it by itself.
    radio.chip->reset();
    for (int i = 0; i < 6; i++)
    {
        block(1000000);
        passes(1);
    }
    if (!radio.chip->receives())
        unsafe("the radio is deaf", 0);
    recovers(radio);
}

// The supply fails at any moment of a pass with a frame: before and in the scan, on
// air, or while the receiver starts. Then the next frame must not go out with what
// the reset left, although the driver has started the receiver of the empty chip.
static uint64_t cutAfterUs = 0;
static void cutInFrame(const Radio &radio)
{
    passes(3);
    const unsigned started = radio.chip->frames, sent = radio.chip->sent;
    radio.chip->resetAt = now + cutAfterUs;
    frame(radio);
    // The supply is back at once, so the radio must be, too: no frame here takes long.
    passes(30);
    if (radio.port.link.state() != fw::radio::LinkState::Listening)
        unsafe("the loss was noticed late", 0);
    const unsigned toEnd = radio.chip->sent - sent;
    if (toEnd == 0)
        unsafe("the frame was lost with the supply", 0);
    // The end is lost with the supply when the driver has not read it yet: RF1 looks
    // every ms, RF2 in each pass. Only then may a whole frame go out once more.
    const uint64_t readsWithinUs = &radio == &radios[0] ? 1100 : 5100;
    const bool unread = radio.chip->unreadUs <= readsWithinUs;
    if (toEnd > (unread ? 2 : 1) || radio.chip->frames - started > 2)
        unsafe("the frame went out too often", 0);
    for (int i = 0; i < 8; i++)
    {
        block(1000000);
        passes(1);
    }
    if (radio.port.link.state() == fw::radio::LinkState::Listening && !radio.chip->receives())
        unsafe("the radio is deaf", 0);
    recovers(radio);
}

// The supply is gone for longer than the first setups need. The radio must be back soon
// after it, and a frame that did not go out before the cut goes out then.
static void longCut(const Radio &radio)
{
    passes(3);
    Chip &chip = *radio.chip;
    const unsigned sent = chip.sent;
    chip.offUs = 1500000;
    chip.resetAt = now + cutAfterUs;
    const uint64_t back = chip.resetAt + chip.offUs;
    frame(radio);
    while (now < back || chip.sent == sent || !chip.receives())
    {
        // A loss after the frame is found by the check of every 5 s.
        if (now > back + (chip.sent == sent ? 3000000 : 5500000))
            unsafe("the radio came back late", 0);
        passes(1);
    }
    chip.offUs = 0;
    recovers(radio);
}

// The power machine asks at any moment around a frame, and cuts the supply at once when
// the radios rest. Then the supply comes back.
static uint64_t restAfterUs = 0;
static RadioRest restAs = RadioRest::Asleep;
static void restsAroundFrame(const Radio &radio)
{
    passes(3);
    const unsigned sent = radio.chip->sent;
    char text[] = "N0CALL>APE32L:>test";
    radio.send(reinterpret_cast<uint8_t *>(text), strlen(text), millis());
    const uint64_t askAt = now + restAfterUs;
    while (now < askAt)
    {
        APRS_poll();
        block(now < askAt ? std::min<uint64_t>(askAt - now, 10000) : 1);
    }
    for (int asked = 0; APRS_rest(restAs) != RestAnswer::Resting; asked++)
    {
        if (asked == 100)
            unsafe("the radio does not come to rest", 0);
        passes(1);
    }
    if (radio.chip->sent != sent + 1)
        unsafe("rest before the frame was sent", 0);
    const uint64_t quiet = transfers;
    for (const Radio &each : radios)
    {
        const Chip &chip = *each.chip;
        if (chip.paOn)
            unsafe("the PA is on in a rest", 0);
        if (restAs != RadioRest::Asleep)
            continue;
        if (!chip.asleep())
            unsafe("the chip does not sleep", 0);
        for (const int pin : {chip.wiring.lna, chip.wiring.txen})
            if (pin >= 0 && level[pin])
                unsafe("the switch is not idle in a rest", pin);
    }
    if (restAs == RadioRest::Asleep)
        for (const Radio &each : radios)
            each.chip->reset();
    passes(100);
    for (const Radio &each : radios)
        setUpRadio(each);
    if (transfers != quiet)
        unsafe("something talked to a chip without a supply", 0);
    APRS_resume();
    frame(radio);
    if (radio.chip->sent != sent + 2)
        unsafe("the frame after the rest was not sent", 0);
    for (const Radio &each : radios)
        if (!each.chip->receives())
            unsafe("the radio is deaf after the rest", 0);
}

// A chip that gives a fault on the way to sleep. The supply goes in any case.
static void restSession(const Radio &radio)
{
    frame(radio);
    for (int i = 0; APRS_rest(RadioRest::Asleep) != RestAnswer::Resting; i++)
    {
        if (i == 3000)
            unsafe("the radio does not come to rest", 0);
        passes(1);
    }
    for (const Radio &each : radios)
    {
        if (each.chip->paOn)
            unsafe("the PA is on in a rest", 0);
        for (const int pin : {each.chip->wiring.lna, each.chip->wiring.txen})
            if (pin >= 0 && level[pin])
                unsafe("the switch is not idle in a rest", pin);
        each.chip->reset();
    }
    block(100000);
    APRS_resume();
    recovers(radio);
}

static void rest()
{
    for (int i = 0; APRS_rest(RadioRest::Asleep) != RestAnswer::Resting; i++)
    {
        if (i == 100)
            unsafe("the radio does not come to rest", 0);
        passes(1);
    }
}

// The rest is called off with the supply still on. Without a reset pin only NSS wakes a chip.
static bool resetPins = false;
static void restCalledOff(const Radio &radio)
{
    for (const Radio &each : radios)
    {
        if (!resetPins)
            each.config.reset_gpio = -1;
        setUpRadio(each);
    }
    frame(radio);
    for (int i = 0; i < 3; i++)
    {
        rest();
        for (const Radio &each : radios)
            if (!each.chip->asleep())
                unsafe("the chip does not sleep", 0);
        APRS_resume();
        passes(3);
        for (const Radio &each : radios)
            if (each.port.link.state() != fw::radio::LinkState::Listening || !each.chip->receives())
                unsafe("the radio is deaf after the rest", 0);
        const unsigned sent = radio.chip->sent;
        frame(radio);
        if (radio.chip->sent != sent + 1)
            unsafe("the frame after the rest was not sent", 0);
    }
}

// A good chip is BUSY for a moment when the rest begins. That is no reason for a reset.
static uint64_t busyForUs = 0;
static void busyBeforeRest(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    frame(radio);
    const unsigned resets = chip->resets;
    chip->busyUntil = now + busyForUs;
    rest();
    if (chip->resets != resets || !chip->asleep() || chip->paOn)
        unsafe("a good chip was reset", 0);
    APRS_resume();
    recovers(radio);
}

// BUSY of one chip stays high from some command of the rest on. The rest holds the poll and
// the loop task, so it must be short, and so must the setups after it: the other radio
// goes on meanwhile.
static int stuckAfter = 0;
static bool stuckForGood = false;
static void stuckInRest(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    frame(radio);
    chip->stuckForGood = stuckForGood;
    if (stuckAfter)
        chip->stuckAfter = stuckAfter;
    else
        chip->stuck = true;
    const uint64_t start = now;
    if (APRS_rest(RadioRest::Asleep) != RestAnswer::Resting)
        unsafe("the radio does not come to rest", 0);
    if (now - start > 100000)
        unsafe("the rest took too long", now - start);
    for (const Radio &each : radios)
    {
        if (each.chip->paOn)
            unsafe("the PA is on in a rest", 0);
        for (const int pin : {each.chip->wiring.lna, each.chip->wiring.txen})
            if (pin >= 0 && level[pin])
                unsafe("the switch is not idle in a rest", pin);
        if (&each != &radio && !each.chip->asleep())
            unsafe("the other chip does not sleep", 0);
    }
    if (!stuckForGood && !chip->asleep())
        unsafe("the chip does not sleep after its reset", 0);
    const bool lost = chip->stuck; // Otherwise the rest had fewer commands.
    chip->stuckAfter = -1;
    APRS_resume();
    for (int i = 0; i < 6000; i++)
    {
        const uint64_t before = now;
        passes(1);
        if (now - before > 200000)
            unsafe("a setup holds the poll", now - before);
        for (const Radio &each : radios)
            if (i > 0 && &each != &radio && !each.chip->receives())
                unsafe("the other radio is deaf", 0);
    }
    if (!lost || !stuckForGood)
        return recovers(radio);
    if (radio.port.link.state() != fw::radio::LinkState::Failed)
        unsafe("nobody noticed the lost chip", 0);
    for (const Radio &each : radios)
        if (&each != &radio)
            recovers(each);
    chip->stuck = false;
    recovers(radio);
}

// What the station of a frame hears of it, or nothing after an error.
static std::vector<uint8_t> hear(StreamChip &chip, const std::string &text)
{
    const size_t before = heard.size();
    chip.received(text);
    passes(3);
    return heard.size() == before + 1 ? heard.back() : std::vector<uint8_t>{};
}

// A header error ends the receiver of these chips like a frame does. It is no fault
// of the chip: the driver only starts the receiver again, and at once.
static void headerError(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    passes(3);
    const unsigned resets = chip->resets;
    const size_t before = heard.size();
    chip->headerError();
    passes(2);
    if (!chip->receives())
        unsafe("deaf after a header error", 0);
    if (heard.size() != before || hear(*chip, otherFrames[0]).empty())
        unsafe("a frame is missing after a header error", 0);
    for (int i = 0; i < 6; i++)
    {
        block(1000000);
        passes(1);
    }
    if (chip->resets != resets)
        unsafe("set up again for a header error", 0);
}

// Two frames before the poll reads, as on RF2 while RF1 transmits. One may be lost,
// but none may be a mixture.
static void twoFrames(const Radio &radio)
{
    auto *chip = dynamic_cast<StreamChip *>(radio.chip);
    if (!chip)
        return;
    passes(3);
    const auto first = hear(*chip, otherFrames[0]), second = hear(*chip, otherFrames[1]);
    if (first.empty() || second.empty() || first == second)
        unsafe("a frame was not heard", 0);
    const size_t before = heard.size();
    chip->received(otherFrames[0]);
    chip->received(otherFrames[1]);
    passes(3);
    if (heard.size() == before)
        unsafe("both frames were lost", 0);
    for (size_t i = before; i < heard.size(); i++)
        if (heard[i] != first && heard[i] != second)
            unsafe("a mixture of two frames", 0);
}

// A frame ends while the poll asks the chip whether it receives, for the check of
// every 5 s and before a transmit. That is no fault, and the frame is not lost.
static uint64_t arrivesAfterUs = 0;
static void arrivesInCheck(const Radio &radio)
{
    if (!dynamic_cast<StreamChip *>(radio.chip))
        return;
    passes(3);
    for (const bool sends : {false, true})
    {
        const unsigned resets = radio.chip->resets, frames = radio.chip->frames;
        const size_t before = heard.size();
        block(5000000);
        radio.chip->arrivesAt = now + arrivesAfterUs;
        if (sends)
            frame(radio);
        passes(3);
        if (radio.chip->resets != resets)
            unsafe("set up again for a frame", 0);
        // One that ends after the receiver was turned off for the transmit is lost.
        if (heard.size() != before + 1 && !sends)
            unsafe("the frame was lost", 0);
        if (radio.chip->frames != frames + sends)
            unsafe("the own frame was not sent", 0);
    }
}

using Case = void (*)(const Radio &);

// Runs one case in a process of its own, since the driver keeps its state in statics.
// Returns the number of transfers, or 0 when it was unsafe.
static uint64_t run(uint8_t type, size_t channel, Case body, Fault kind, uint64_t at)
{
    int ends[2];
    if (pipe(ends))
        abort();
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0)
    {
        fault = kind;
        faultAt = at;
        limit = now + 4000000000;
        lastBlock = now;
        board(type);
        body(radios[channel]);
        (void)!write(ends[1], &transfers, sizeof(transfers));
        fflush(stdout);
        _Exit(0);
    }
    close(ends[1]);
    uint64_t count = 0;
    (void)!read(ends[0], &count, sizeof(count));
    close(ends[0]);
    int result = 0;
    waitpid(child, &result, 0);
    return result == 0 ? count : 0;
}

int main(int argc, char **argv)
{
#if defined(T_BEAM_S3_1W)
    const std::vector<uint8_t> types{RF_SX1262};
#elif defined(RF2)
    const std::vector<uint8_t> types{RF_SX1262};
#else
    const std::vector<uint8_t> types{RF_SX1262, RF_SX1268, RF_SX1278, RF_SX1280};
#endif
#ifdef RF2
    const size_t channels = 2;
#else
    const size_t channels = 1;
#endif
    // type, channel, fault, transfer, moment of a cut: one run with a trace
    if (argc >= 5)
    {
        trace = true;
        cutAfterUs = argc > 5 ? atoll(argv[5]) : 0;
        run(types[atoi(argv[1])], atoi(argv[2]), cutAfterUs ? cutInFrame : session, static_cast<Fault>(atoi(argv[3])), atoll(argv[4]));
        return 0;
    }
    unsigned runs = 0, failures = 0;
    for (size_t type = 0; type < types.size(); type++)
        for (size_t channel = 0; channel < channels; channel++)
        {
            const auto check = [&](const char *name, Case body, Fault kind, uint64_t at) {
                const uint64_t count = run(types[type], channel, body, kind, at);
                ++runs;
                if (count == 0 && ++failures <= 40)
                    printf("  FAIL %s: type %zu, RF%zu, fault %d (%s) at transfer %llu\n", name, type, channel + 1,
                           static_cast<int>(kind), faultNames[static_cast<int>(kind)], static_cast<unsigned long long>(at));
                return count;
            };
            check("BUSY after SPI", busyAfterTransfer, Fault::None, 0);
            check("BUSY with IRQ", busyWithIrq, Fault::None, 0);
            check("completion before reset", completionBeforeReset, Fault::None, 0);
            check("overrun", overrun, Fault::None, 0);
            check("long frame", longFrame, Fault::None, 0);
            check("late receive", lateReceive, Fault::None, 0);
            const uint64_t inSetup = check("setup", setupOnly, Fault::None, 0);
            // An SX127x has no status: there the fault is a wrong register.
            for (const Fault kind : {Fault::BadStatus, Fault::NoAnswer})
                for (uint64_t at = 1; at <= inSetup && !RadioSlot::isSX127x(types[type]); at++)
                    check("setup", setupOnly, kind, at);
            for (const uint64_t after : {uint64_t(1000), uint64_t(5000), uint64_t(18000), uint64_t(100000), uint64_t(990000),
                                         uint64_t(2500000), uint64_t(7000000), uint64_t(17000000), never})
            {
                startsAfterUs = after;
                check("slow start", slowStart, Fault::None, 0);
            }
            startsAfterUs = 0;
            check("supply cut", supplyCut, Fault::None, 0);
            for (cutAfterUs = 100; cutAfterUs < 60000; cutAfterUs += 97)
                check("cut in a frame", cutInFrame, Fault::None, 0);
            for (cutAfterUs = 100; cutAfterUs < 60000; cutAfterUs += 997)
                check("long cut", longCut, Fault::None, 0);
            for (const RadioRest level : {RadioRest::Asleep, RadioRest::Hold})
            {
                restAs = level;
                for (restAfterUs = 1; restAfterUs < 80000; restAfterUs += 331)
                    check("rest around a frame", restsAroundFrame, Fault::None, 0);
            }
            const uint64_t inRest = check("rest", restSession, Fault::None, 0);
            for (const Fault kind : {Fault::BadStatus, Fault::NoAnswer, Fault::Ignored, Fault::SlowBusy, Fault::WrongData})
                for (uint64_t at = 1; at <= inRest; at++)
                    check("rest", restSession, kind, at);
            for (const bool with : {true, false})
            {
                resetPins = with;
                check("rest called off", restCalledOff, Fault::None, 0);
            }
            for (busyForUs = 500; busyForUs < 19000; busyForUs += 3000)
                check("BUSY before a rest", busyBeforeRest, Fault::None, 0);
            for (const bool forGood : {false, true})
            {
                stuckForGood = forGood;
                for (stuckAfter = 0; stuckAfter < 8; stuckAfter++)
                    check("BUSY stuck in a rest", stuckInRest, Fault::None, 0);
            }
            check("header error", headerError, Fault::None, 0);
            check("two frames", twoFrames, Fault::None, 0);
            for (arrivesAfterUs = 1; arrivesAfterUs < 12000; arrivesAfterUs += 13)
                check("frame in a check", arrivesInCheck, Fault::None, 0);
            check("hangs after a frame", hangsAfterFrame, Fault::None, 0);
            check("deaf while sending", deafWhileSending, Fault::None, 0);
            const uint64_t count = check("session", session, Fault::None, 0);
            for (const Fault kind : {Fault::BadStatus, Fault::NoAnswer, Fault::Ignored, Fault::SlowBusy, Fault::WrongData})
                for (uint64_t at = 1; at <= count; at++)
                    check("session", session, kind, at);
        }
    printf("%u runs, %u unsafe\n", runs, failures);
    return failures != 0;
}
