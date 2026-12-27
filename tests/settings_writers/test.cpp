#include "board/led.h"
#include "board/profile.h"
#include "gnss/clock.h"
#include "web/live.h"
#include "config.h"
#include "config_persistence.h"
#include "bus/uart.h"
#include "gnss/quality.h"
#include "position/gnss.h"
#include "quality_internal.h"
#include "freertos/FreeRTOS.h"

#include <cmath>
#include <cstdarg>
#include <ctime>
#include <sys/time.h>
#include <functional>
#include <iterator>
#include <new>
#include <string>
#include <utility>
#include <vector>

using fw::settings::Edit;
using std::isfinite;
using std::abs;

class String : public std::string
{
public:
    using std::string::string;
    String(std::string value) : std::string(std::move(value)) {}
    explicit String(int value) : std::string(std::to_string(value)) {}
};

#include "../../src/aprs/intervals.h"
#include "../../src/aprs/position_text.h"
#include "weather.h"
#include "weather/report.h"
#include <string_view>
#include <thread>

// The report source reads these from the firmware main.h and aprs/tx.h.
#define LOG_WX (1 << 3)
#define RF_CHANNEL (1 << 0)
#define INET_CHANNEL (1 << 1)
#define RF2_CHANNEL (1 << 2)

namespace fw::aprs {
std::string_view getPathView(int idx);
}

#include "../../src/aprs/reports.h"

Configuration config;
SensorData sen[SENSOR_NUMBER];
const char GNSS_PORT[5][6] = {"NONE", "UART0", "UART1", "UART2", "TCP"};
constexpr unsigned SERIAL_8N1 = 0x800001c;
unsigned long timerGPS, timerGPS_old, gnssNmeaSent;
bool firstGpsTime = true;


static std::vector<std::string> logs;
static std::function<void()> nextFormat;

static void logMessage(const char *format, ...)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    logs.emplace_back(message);
}

#define log_e logMessage
#define log_d logMessage

class Stream
{
public:
    std::string input;
    std::string output;
    size_t offset = 0;
    std::function<void()> nextRead;

    int available() const { return input.size() - offset; }
    int read()
    {
        assert(!mock::ownsDataLock && !mock::ownsSecondaryLock && available());
        const int value = input[offset++];
        if (nextRead)
        {
            auto hook = std::exchange(nextRead, {});
            hook();
        }
        return value;
    }
    void println(const char *command)
    {
        assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
        output += command;
        output += "\r\n";
    }
};

static bool failBegin = false;
static std::function<void()> onBegin;

struct HardwareSerial : Stream
{
    unsigned begins = 0;
    unsigned long baud = 0;
    int8_t rx = -1;
    int8_t tx = -1;

    void begin(unsigned long speed, unsigned mode, int8_t receive, int8_t transmit)
    {
        assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
        assert(mode == SERIAL_8N1);
        ++begins;
        baud = speed;
        rx = receive;
        tx = transmit;
        if (onBegin)
        {
            auto hook = std::exchange(onBegin, {});
            hook();
        }
    }
};

HardwareSerial Serial0, Serial1;
#if SOC_UART_NUM > 2
HardwareSerial Serial2;
#endif

static void *taskGPSHandle = nullptr;
static unsigned taskStarts = 0;
static bool failTaskCreate = false;
constexpr unsigned STACK_TASK_GPS = 4096;
void taskGPS(void *);
static std::function<void()> onTaskCreate;
constexpr int pdPASS = 1;

static int xTaskCreatePinnedToCore(void (*entry)(void *), const char *, unsigned,
                                    void *, unsigned, void **handle, unsigned)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock && entry == taskGPS);
    ++taskStarts;
    if (failTaskCreate)
    {
        *handle = &failTaskCreate; // Even a failed create may have written its output.
        return pdFALSE;
    }
    // FreeRTOS publishes the handle before the new task can run.
    *handle = &taskStarts;
    if (onTaskCreate)
    {
        auto hook = std::exchange(onTaskCreate, {});
        hook();
    }
    return pdPASS;
}

using namespace fw::bus;

static HardwareSerial *const ports[] = {&Serial0, &Serial1,
#if SOC_UART_NUM > 2
                                        &Serial2
#else
                                        nullptr
#endif
};
static bool ready[3]{};
static bool preparing[3]{};
static std::function<void()> onTxBorrow;
static std::function<void()> onPrepare;
static SerialRole owner[3]{SerialRole::Gnss, SerialRole::Gnss, SerialRole::Gnss};
static std::vector<std::string> nmeaLines;
static std::string gnssBytes;
#ifdef GNSS_QUALITY_TEST
#include <TinyGPS++.h>
static struct : TinyGPSPlus
{
    bool encode(char c)
    {
        gnssBytes += c;
        return TinyGPSPlus::encode(c);
    }
} gps;
static std::vector<fw::position::PositionSnapshot> forwardedPositions;
#else
class TinyGPSPlus
{
public:
    bool encode(char byte) { gnssBytes += byte; return false; }
    unsigned long charsProcessed() const { return gnssBytes.size(); }
    unsigned long passedChecksum() const { return 0; }
    unsigned long sentencesWithFix() const { return 0; }
    unsigned long failedChecksum() const { return 0; }
    struct { unsigned value() { return 0; } } satellites;
    struct { int32_t value() { return 0; } } hdop;
    struct { bool isUpdated() { return false; } uint32_t age() { return 0; } } time, date;
    struct { bool isValid() { return false; } double lat() { return 0; } double lng() { return 0; } } location;
};
static TinyGPSPlus gps;
static fw::gnss::FixQuality gpsQuality{};
fw::gnss::FixQuality fw::gnss::fixQuality() { return gpsQuality; }
void fw::gnss::updatePosition(TinyGPSPlus &parser, SentenceTerms)
{
    gpsQuality = {parser.satellites.value(), parser.hdop.value()};
}
void fw::gnss::invalidatePosition() { gpsQuality = {}; }
static unsigned positionAgeRefreshes = 0;
void fw::gnss::refreshPositionAge(TinyGPSPlus &) { ++positionAgeRefreshes; }
#endif
static bool watchingNmea = true;
bool fw::web::someoneWatches(Live kind) { assert(kind == Live::Nmea); return watchingNmea; }
void fw::web::showLive(Live kind, const char *line, size_t size)
{
    assert(kind == Live::Nmea && size <= 200);
    nmeaLines.emplace_back(line, size);
#ifdef GNSS_QUALITY_TEST
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    fw::position::PositionSnapshot snapshot{};
    const auto status = fw::gnss::copyLatest(snapshot);
    assert(status == fw::data::ReadStatus::Ok || status == fw::data::ReadStatus::Empty);
    const auto quality = fw::gnss::fixQuality();
    // A new RMC can follow an expired GGA. The snapshot retains the raw
    // values, but the quality accessor only exposes a current GGA.
    const auto expected = snapshot.value.qualityValid ? snapshot.value.quality : fw::gnss::FixQuality{};
    assert(quality.satellites == expected.satellites);
    assert(quality.hdopHundredths == expected.hdopHundredths);
    forwardedPositions.push_back(snapshot);
    assert(!gps.satellites.isUpdated() && !gps.hdop.isUpdated());
#endif
}
static struct { bool isConnected() { return true; } } WiFi;
struct IPAddress
{
    std::string host;
    void fromString(const char *text) { host = text; }
};
static struct : Stream
{
    bool online = true;
    bool failConnect = false;
    std::function<void()> onConnect;
    unsigned stops = 0;
    std::vector<std::string> connections;
    bool connected() { return online; }
    void stop()
    {
        assert(!mock::ownsDataLock && online);
        ++stops;
        online = false;
        input.clear();
        offset = 0;
    }
    int connect(const IPAddress &ip, unsigned port, unsigned timeout)
    {
        assert(!mock::ownsDataLock && !online && timeout == 5000);
        connections.push_back(ip.host + ":" + std::to_string(port));
        if (onConnect)
            onConnect();
        online = !failConnect;
        return online;
    }
} gnssClient;
static tmElements_t synced{};
static unsigned clockSyncs = 0;
bool fw::gnss::syncClock(const tmElements_t &utc)
{
    ++clockSyncs;
    synced = utc;
    return true;
}
#ifdef GNSS_QUALITY_TEST
#include "receiver_time.inc"
#else
static tmElements_t receiverTime() { assert(false); return {}; }
#endif
static unsigned long micros() { return 0; }
static unsigned long currentMillis = 0;
unsigned long millis()
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    return currentMillis;
}
constexpr int portTICK_PERIOD_MS = 1;
struct StopTask {};
static int remainingBursts;
static std::function<void()> beforeBurst;
static void vTaskDelay(unsigned ticks)
{
    if (ticks != 10)
        return;
    if (remainingBursts-- == 0)
        throw StopTask{};
    if (beforeBurst)
        beforeBurst();
}

static bool gnssConflict(const fw::settings::SerialSettings &s)
{
    return (s.tncEnabled && s.tncMode >= 1 && s.tncMode <= 3 &&
            s.tncChannel == s.gnssChannel) ||
           s.atChannel == s.gnssChannel ||
           s.modbusChannel == s.gnssChannel ||
           s.externalUart + 1 == s.gnssChannel;
}

static SerialPort mockGnssPort(const fw::settings::SerialSettings &s, UartDirection direction,
                               bool allowDisabled)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    const int i = s.gnssChannel - 1;
    if (i < 0 || i >= 3 || !ports[i])
        return {nullptr, SerialEndpoint::Unsupported, SerialStatus::Unsupported};
    const auto endpoint = static_cast<SerialEndpoint>(static_cast<int>(SerialEndpoint::Uart0) + i);
    if (owner[i] != SerialRole::Gnss || (!ready[i] && gnssConflict(s)))
        return {nullptr, endpoint, SerialStatus::Conflict};
    if (!s.uart[i].enabled && !allowDisabled)
        return {nullptr, endpoint, SerialStatus::Disabled};
    if (!ready[i] || preparing[i])
        return {nullptr, endpoint, SerialStatus::NotReady};
    const auto &u = s.uart[i];
    if (ports[i]->baud == 0 || (u.baud && ports[i]->baud != u.baud) ||
        ports[i]->rx != u.rx || ports[i]->tx != u.tx)
        return {nullptr, endpoint, SerialStatus::PendingReboot};
    if ((direction == UartDirection::Rx && u.rx < 0) ||
        (direction == UartDirection::Tx && u.tx < 0))
        return {nullptr, endpoint, SerialStatus::DirectionUnavailable};
    return {ports[i], endpoint, SerialStatus::Ready, static_cast<uint32_t>(ports[i]->baud)};
}

namespace fw::bus {
SerialPort serialPort(const settings::SerialSettings &s, SerialRole role, UartDirection direction)
{
    assert(role == SerialRole::Gnss);
    if (direction == UartDirection::Tx && onTxBorrow)
    {
        auto hook = std::exchange(onTxBorrow, {});
        hook();
    }
    return mockGnssPort(s, direction, false);
}

SerialPort prepareGnssUart(const settings::SerialSettings &s)
{
    if (onPrepare)
        onPrepare();
    const int i = s.gnssChannel - 1;
    const bool demand = i > 0 && i < 3 && !s.uart[i].enabled;
    auto result = mockGnssPort(s, UartDirection::Rx, demand);
    if (result.status != SerialStatus::NotReady || !demand || preparing[i])
        return result;
    const auto &u = s.uart[i];
    if (u.rx < 0)
        return {nullptr, result.endpoint, SerialStatus::DirectionUnavailable};
    preparing[i] = true;
    ports[i]->begin(u.baud ? u.baud : 9600, SERIAL_8N1, u.rx, u.tx);
    preparing[i] = false;
    if (failBegin)
        return {nullptr, result.endpoint, SerialStatus::NotReady};
    ready[i] = true;
    return mockGnssPort(s, UartDirection::Rx, true);
}
} // namespace fw::bus

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "gnss.inc"
#pragma GCC diagnostic pop

// Observe the linked formatter with either libc entry point.
static void beforeFormat()
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    if (nextFormat)
    {
        auto hook = std::exchange(nextFormat, {});
        hook();
    }
}

extern "C" int __real_vsnprintf(char *, size_t, const char *, va_list);
extern "C" int __wrap_vsnprintf(char *dest, size_t capacity, const char *format, va_list args)
{
    beforeFormat();
    return __real_vsnprintf(dest, capacity, format, args);
}

#ifdef __GLIBC__
extern "C" int __real___vsnprintf_chk(char *, size_t, int, size_t, const char *, va_list);
extern "C" int __wrap___vsnprintf_chk(char *dest, size_t capacity, int flags, size_t room,
                                      const char *format, va_list args)
{
    beforeFormat();
    return __real___vsnprintf_chk(dest, capacity, flags, room, format, args);
}
#endif

extern "C" time_t __wrap_time(time_t *dest)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    constexpr time_t now = 1700000000;
    if (dest)
        *dest = now;
    return now;
}

extern "C" void *__real_calloc(size_t, size_t);
extern "C" void *__wrap_calloc(size_t count, size_t size)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    return __real_calloc(count, size);
}


namespace fw::aprs {
std::string_view getPathView(int)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    return "WIDE1-1";
}
} // namespace fw::aprs

// Published sensor rows built from sen[] for the weather report.
constexpr uint32_t weatherInputs = 1;
uint32_t fw::sensor::requestedInputsVersion()
{
    assert(mock::ownsDataLock || mock::failMutex);
    return weatherInputs;
}
fw::data::ReadStatus fw::sensor::copyLatest(SensorSnapshot &out, uint32_t expected)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    if (expected != weatherInputs)
        return fw::data::ReadStatus::ConfigChanged;
    out = {};
    out.revision = 1;
    out.value.inputsVersion = weatherInputs;
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
    {
        out.value.rows[row].sample = sen[row].sample;
        out.value.rows[row].average = sen[row].average;
        if (sen[row].visable)
            out.value.visible |= uint16_t(1u << row);
    }
    return fw::data::ReadStatus::Ok;
}

fw::data::ReadStatus fw::sensor::copyCurrent(SensorSnapshot &out, uint32_t expected)
{
    return copyLatest(out, expected);
}

// GNSS fix of the weather report; the quality build links the real producer.
static fw::position::PositionSnapshot weatherFix{};
#ifndef GNSS_QUALITY_TEST
fw::data::ReadStatus fw::gnss::capturePosition(fw::position::PositionSnapshot &out)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    out = weatherFix;
    return fw::data::ReadStatus::Ok;
}
#endif

#include "core/features.h"
#include "weather_report.inc"

static std::function<void(const Configuration &)> inspectSnapshot;

bool saveConfiguration(const char *filename, const Configuration &snapshot)
{
    assert(!mock::ownsDataLock && !mock::ownsSecondaryLock);
    assert(strcmp(filename, "/default.cfg") == 0 && &snapshot != &config);
    assert(inspectSnapshot);
    inspectSnapshot(snapshot);
    return true;
}
LoadResult loadConfiguration(const char *, Configuration &)
{
    std::abort();
}

static void configureUarts()
{
    config.gnss_enable = true;
    config.gnss_channel = 2;
    config.uart0_enable = false;
    config.uart0_baudrate = 115200;
    config.uart0_rx_gpio = 3;
    config.uart0_tx_gpio = 1;
    config.uart1_enable = false;
    config.uart1_baudrate = 38400;
    config.uart1_rx_gpio = 44;
    config.uart1_tx_gpio = 43;
    config.uart2_enable = false;
    config.uart2_baudrate = 0;
    config.uart2_rx_gpio = 6;
    config.uart2_tx_gpio = 5;
    Serial0 = {};
    Serial1 = {};
#if SOC_UART_NUM > 2
    Serial2 = {};
#endif
    logs.clear();
    fw::settings::publishSerialSettings();
}

static void publish()
{
    fw::settings::publishSerialSettings();
}

static void markActive(int i)
{
    const auto u = fw::settings::serialSettings().uart[i];
    ports[i]->baud = u.baud ? u.baud : 9600;
    ports[i]->rx = u.rx;
    ports[i]->tx = u.tx;
    ready[i] = true;
}

static void testUartWire()
{
    configureUarts();
    config.gnss_channel = 0;
    publish();
    gnssPrepareUart();
    config.gnss_channel = 4;
    publish();
    gnssPrepareUart();
    assert(logs.empty());
    for (const int channel : {-1, 5})
    {
        config.gnss_channel = channel;
        publish();
        gnssPrepareUart();
        sendGnssBootCommand();
    }
    config.gnss_channel = 2;
    config.gnss_enable = false;
    publish();
    gnssPrepareUart();
    assert(Serial1.begins == 0);

    config.gnss_enable = true;
    config.gnss_channel = 1;
    publish();
    gnssPrepareUart();
    assert(Serial0.begins == 0 && !config.uart0_enable);
    config.uart0_enable = true;
    publish();
    markActive(0);
    gnssPrepareUart();
    assert(Serial0.begins == 0 && config.uart0_enable);

    config.gnss_channel = 2;
    config.ext_tnc_enable = true;
    config.ext_tnc_mode = 2;
    config.ext_tnc_channel = 2;
    config.modbus_enable = true;
    config.modbus_channel = 2;
#ifdef PPPOS
    config.ppp_enable = true;
    config.ppp_serial = 1;
#endif
    publish();
    gnssPrepareUart();
    assert(Serial1.begins == 0);
    config.ext_tnc_enable = false;
    config.modbus_enable = false;
#ifdef PPPOS
    config.ppp_enable = false;
#endif
    publish();
    gnssPrepareUart();
    assert(!config.uart1_enable && Serial1.begins == 1);
    assert(Serial1.baud == 38400 && Serial1.rx == 44 && Serial1.tx == 43);
    gnssPrepareUart();
    assert(Serial1.begins == 1);

    config.gnss_channel = 3;
    publish();
    gnssPrepareUart();
#if SOC_UART_NUM > 2
    assert(!config.uart2_enable && Serial2.begins == 1);
    assert(Serial2.baud == 9600 && Serial2.rx == 6 && Serial2.tx == 5);
    gnssPrepareUart();
    assert(Serial2.begins == 1);
#endif

    config.gnss_channel = 2;
    publish();
    gnssStartTask();
    gnssStartTask();
    assert(taskStarts == 1 && Serial1.begins == 1);
}

static void testGnssFailure()
{
    configureUarts();
    failBegin = true;
    gnssPrepareUart();
    assert(Serial1.begins == 1);
    failBegin = false;
    gnssPrepareUart();
    assert(!config.uart1_enable && Serial1.begins == 2);
}

static void runGps(int bursts)
{
    remainingBursts = bursts;
    try
    {
        taskGPS(nullptr);
        assert(false);
    }
    catch (const StopTask &) {}
}

static void testGnssCommands()
{
    configureUarts();
    strcpy(config.gnss_at_command, "AT");
    config.uart1_enable = true;
    config.uart1_tx_gpio = -1;
    publish();
    markActive(1);
    sendGnssBootCommand();
    runGps(0);
    assert(Serial1.output.empty());
    config.uart1_tx_gpio = 43;
    publish();
    markActive(1);
    owner[1] = SerialRole::At;
    sendGnssBootCommand();
    runGps(0);
    assert(Serial1.output.empty());
    owner[1] = SerialRole::Gnss;
    strcpy(config.gnss_at_command, "AT+TEST");
    sendGnssBootCommand();
    assert(Serial1.output.empty());
    runGps(0);
    assert(Serial1.output == "AT+TEST\r\n");
    strcpy(config.gnss_at_command, "A");
    sendGnssBootCommand();
    runGps(0);
    assert(Serial1.output == "AT+TEST\r\nA\r\n");
}

static void testGnssBurst()
{
    configureUarts();
    config.uart0_enable = true;
    config.uart1_enable = true;
    publish();
    markActive(0);
    markActive(1);
    Serial1.input = "$OLD,a-very-long-partial-sentence";
    Serial0.input = "suffix12345\r\n$NEW,0123456789\r\n";
    Serial1.nextRead = [] {
        Edit edit;
        assert(edit);
        config.gnss_channel = 1;
    };
    runGps(3);
    assert(Serial1.offset == Serial1.input.size());
    assert(gnssBytes == "$OLD,a-very-long-partial-sentence$NEW,0123456789\r\n");
    assert(nmeaLines.size() == 1 && nmeaLines[0] == "$NEW,0123456789\r");

    gnssBytes.clear();
    nmeaLines.clear();
    owner[0] = SerialRole::At;
    Serial0.input = "$REJECTED,0123456789\r";
    Serial0.offset = 0;
    runGps(1);
    assert(gnssBytes.empty() && nmeaLines.empty() && Serial0.offset == 0);
}

static void testGnssRoleEdit()
{
    configureUarts();
    onBegin = [] {
        Edit edit;
        assert(edit);
        config.ext_tnc_enable = true;
        config.ext_tnc_mode = 2;
        config.ext_tnc_channel = 2;
    };
    gnssPrepareUart();
    // The port is reserved for GNSS by then, as after a later edit.
    strcpy(config.gnss_at_command, "AT");
    sendGnssBootCommand();
    assert(Serial1.begins == 1 && !config.uart1_enable && Serial1.output == "AT\r\n");
}

static void testGnssTncModeEdit()
{
    configureUarts();
    config.ext_tnc_enable = true;
    config.ext_tnc_mode = 0;
    config.ext_tnc_channel = 2;
    strcpy(config.gnss_at_command, "AT");
    publish();
    onBegin = [] {
        Edit edit;
        assert(edit);
        config.ext_tnc_mode = 2;
    };
    gnssPrepareUart();
    sendGnssBootCommand();
    runGps(0);
    assert(Serial1.begins == 1 && !config.uart1_enable && Serial1.output == "AT\r\nAT\r\n");
}

static void testGnssStartDuringBegin()
{
    configureUarts();
    strcpy(config.gnss_at_command, "AT");
    onTaskCreate = [] { runGps(0); };
    onBegin = [] { gnssStartTask(); };
    gnssStartTask();
    assert(taskStarts == 1 && Serial1.begins == 1);
    assert(Serial1.output == "AT\r\n");
}

static void testGnssChannelDuringStart(bool duringCreate)
{
    configureUarts();
    strcpy(config.gnss_at_command, "AT");
#if SOC_UART_NUM > 2
    constexpr int nextChannel = 3;
#else
    constexpr int nextChannel = 1;
    config.uart0_enable = true;
    publish();
    markActive(0);
#endif
    const auto changeChannel = [] {
        {
            Edit edit;
            assert(edit);
            config.gnss_channel = nextChannel;
        }
        gnssStartTask();
#if SOC_UART_NUM > 2
        assert(Serial2.begins == 0);
#endif
    };
    if (duringCreate)
        onTaskCreate = [&] {
            changeChannel();
            runGps(0);
        };
    else
    {
        onBegin = [&] {
            changeChannel();
            assert(taskStarts == 0);
        };
        onTaskCreate = [] { runGps(0); };
    }
    gnssStartTask();
    assert(taskStarts == 1 && Serial1.begins == 1 && Serial1.output.empty());
    assert(ports[nextChannel - 1]->output == "AT\r\n");
}

static void testGnssChannelDuringCommand()
{
    configureUarts();
    config.gnss_channel = 1;
    strcpy(config.gnss_at_command, "AT");
    publish();
    onTxBorrow = [] {
        {
            Edit edit;
            assert(edit);
            config.gnss_channel = 2;
        }
        gnssStartTask();
    };
    onTaskCreate = [] { runGps(1); };
    gnssStartTask();
    assert(taskStarts == 1 && !config.uart1_enable && Serial1.begins == 1);
    assert(Serial0.output.empty() && Serial1.output == "AT\r\n");
}

static void testGnssContinuousStartRequests()
{
    configureUarts();
    strcpy(config.gnss_at_command, "AT");
    Serial1.input = "$TEST,0123456789\r";
    unsigned prepareCalls = 0;
    onPrepare = [&] {
        ++prepareCalls;
        gnssStartTask();
    };
    onTaskCreate = [] { runGps(2); };
    gnssStartTask();
    onPrepare = {};
    assert(taskStarts == 1 && Serial1.begins == 1);
    assert(prepareCalls <= 5);
    assert(Serial1.output == "AT\r\n" && gnssBytes == Serial1.input);
}

static void testGnssTcpTransition()
{
    configureUarts();
    config.uart1_enable = true;
    publish();
    markActive(1);
    Serial1.input = "$OLD,a-very-long-partial-sentence";
    gnssClient.input = "suffix12345\r\n$TCP,0123456789\r\n";
    Serial1.nextRead = [] {
        Edit edit;
        assert(edit);
        config.gnss_channel = 4;
    };
    runGps(2);
    assert(gnssBytes == "$OLD,a-very-long-partial-sentence$TCP,0123456789\r\n");
    assert(nmeaLines.size() == 1 && nmeaLines[0] == "$TCP,0123456789\r");
}

static void testGnssBoundedInput()
{
    configureUarts();
    config.gnss_channel = 4;
    publish();
    const std::string frame = "$FIX,0123456789\r";
    gnssClient.input = std::string(100000, 'x') + frame;
    gnssClient.nextRead = [] {
        Edit edit;
        assert(edit);
        config.gnss_enable = false;
    };
    unsigned pass = 0;
    beforeBurst = [&] {
        if (++pass == 2)
            assert(gnssClient.offset == 1 && gnssBytes.empty());
    };
    runGps(2);
    assert(gnssClient.stops == 1 && !gnssClient.online && nmeaLines.empty());

    // A read budget covers both noise and accepted bytes. Continue the
    // frame next pass without dropping the starting '$' or its prefix.
    config.gnss_enable = true;
    publish();
    gnssClient.online = true;
    gnssClient.input = std::string(gnssBurstLimit * 2 - 4, 'x') + frame;
    pass = 0;
    beforeBurst = [&] {
        if (++pass == 2)
            assert(gnssClient.offset == gnssBurstLimit && gnssBytes.empty());
        if (pass == 3)
            assert(gnssClient.offset == gnssBurstLimit * 2 && gnssBytes == frame.substr(0, 4));
    };
    runGps(3);
    assert(gnssBytes == frame && nmeaLines.size() == 1 && nmeaLines[0] == frame);

    config.gnss_channel = 2;
    config.uart1_enable = true;
    publish();
    markActive(1);
    Serial1.input = std::string(gnssBurstLimit + 5, 'x') + frame;
    pass = 0;
    beforeBurst = [&] {
        if (++pass == 2)
            assert(Serial1.offset == gnssBurstLimit && gnssBytes == frame);
    };
    runGps(2);
    beforeBurst = {};
    assert(gnssBytes == frame + frame && nmeaLines.size() == 2 && nmeaLines[1] == frame);
}

static void testGnssTcpPeer()
{
    configureUarts();
    config.uart1_enable = true;
    config.gnss_channel = 4;
    strcpy(config.gnss_tcp_host, "192.0.2.1");
    config.gnss_tcp_port = 5001;
    publish();
    markActive(1);
    gnssClient.online = false;
    unsigned pass = 0;
    beforeBurst = [&] {
        ++pass;
        if (pass == 2 || pass == 4 || pass == 6 || pass == 9)
        {
            assert(gnssClient.online);
            gnssClient.input += "suffix1234567\r\n$FIX," + std::to_string(pass) + ",123456789\r\n$PARTIAL";
            return;
        }
        if (pass == 1)
            return;
        Edit edit;
        assert(edit);
        if (pass == 8)
        {
            config.gnss_channel = 4;
            return;
        }
        // Old socket stays connected and has unread data during the edit.
        gnssClient.input += "$STALE,123456789\r";
        if (pass == 3)
            strcpy(config.gnss_tcp_host, "192.0.2.2");
        else if (pass == 5)
            config.gnss_tcp_port = 5002;
        else if (pass == 7)
        {
            config.gnss_channel = 2;
            Serial1.input = "suffix1234567\r\n$UART,123456789\r";
        }
        else
            config.gnss_enable = false;
    };
    runGps(10);
    beforeBurst = {};
    assert(gnssClient.stops == 4 && !gnssClient.online && !gnssClient.available());
    assert((gnssClient.connections == std::vector<std::string>{
        "192.0.2.1:5001", "192.0.2.2:5001", "192.0.2.2:5002", "192.0.2.2:5002"}));
    assert(gnssBytes.find("STALE") == std::string::npos);
    assert((nmeaLines == std::vector<std::string>{
        "$FIX,2,123456789\r", "$FIX,4,123456789\r", "$FIX,6,123456789\r",
        "$UART,123456789\r", "$FIX,9,123456789\r"}));
}

#ifdef GNSS_QUALITY_TEST
static std::string nmeaFrame(const std::string &body)
{
    unsigned checksum = 0;
    for (unsigned char c : body)
        checksum ^= c;
    char suffix[5];
    snprintf(suffix, sizeof(suffix), "*%02X\r", checksum & 255u);
    return "$" + body + suffix;
}

static void testGnssQuality()
{
    configureUarts();
    config.uart1_enable = true;
    publish();
    markActive(1);
    const std::string uart = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.90,545.4,M,46.9,M,,*77\r";
    const std::string bad = "$GPGGA,123522,,,,,0,17,09.17,,,,,,*45\r";
    const std::string rmc = "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r";
    const std::string tcp = "$GNGGA,123520,4807.038,N,01131.000,E,1,14,2.34,545.4,M,46.9,M,,*62\r";
    const std::string noFix = "$GPGGA,123521,,,,,0,00,99.99,,,,,,*4E\r";
    Serial1.input = uart + "\n";
    gnssClient.input = "partial,0123456789\r\n" + bad + "\n" + rmc + "\n" + tcp + "\n" + noFix + "\n";
    Serial1.nextRead = [] {
        Edit edit;
        assert(edit);
        config.gnss_channel = 4;
    };
    runGps(2);
    // UART yields at CR. TCP skips the partial line and drains the burst.
    assert(gnssBytes == uart + bad + "\n" + rmc + "\n" + tcp + "\n" + noFix + "\n");
    assert(gps.passedChecksum() == 3 && gps.failedChecksum() == 1);
    assert((nmeaLines == std::vector<std::string>{uart, bad, rmc, tcp, noFix}));
    // The UART fix is withdrawn before TCP. Its bad sentence cannot restore
    // the old publication, and its RMC cannot borrow altitude from the UART.
    const fw::gnss::FixQuality expected[] = {{8, 90}, {}, {}, {14, 234}, {0, 9999}};
    const uint32_t revisions[] = {1, 0, 2, 3, 4};
    assert(forwardedPositions.size() == std::size(expected));
    for (size_t i = 0; i < forwardedPositions.size(); ++i)
    {
        const auto &snapshot = forwardedPositions[i];
        assert(snapshot.revision == revisions[i]);
        if (i == 1)
        {
            assert(!snapshot.value.valid && !snapshot.value.qualityValid);
            continue;
        }
        assert(snapshot.value.source == fw::position::Source::Gnss);
        assert(snapshot.value.quality.satellites == expected[i].satellites);
        assert(snapshot.value.quality.hdopHundredths == expected[i].hdopHundredths);
        assert(snapshot.value.valid && snapshot.value.timeValid && snapshot.value.locationUpdated);
        assert(snapshot.value.altitudeValid == (i != 2) && snapshot.value.qualityValid == (i != 2));
        assert(snapshot.value.locationSeq == (i == 0 ? 1u : i == 2 ? 2u : 3u));
        assert(snapshot.value.latitude == 48.1173 && snapshot.value.altitudeCm == (i == 2 ? 0 : 54540));
        assert(snapshot.value.dateValid == (i >= 2));
        if (i >= 2)
        {
            assert(snapshot.value.date == 230394);
            assert(snapshot.value.speedKmh() == _GPS_KMPH_PER_KNOT * 2240 / 100.0);
            assert(snapshot.value.speedCentiKnots == 2240 && snapshot.value.speedKnots() == 22.4);
            assert(snapshot.value.courseDeg == 84.4);
        }
    }
    // GGA alone cannot set the date. The RMC that follows sets the clock
    // immediately, using its own time despite later GGAs in the same burst.
    assert(gps.location.isUpdated() && !gps.date.isUpdated() && gps.time.isUpdated());
    assert(clockSyncs == 1);
    assert(synced.Year == 2094 - 1970 && synced.Month == 3 && synced.Day == 23);
    assert(synced.Hour == 12 && synced.Minute == 35 && synced.Second == 19);

    // The receiver goes silent. taskGPS still ages the published fix on its
    // regular loop passes, without any new sentence.
    const auto copyPosition = [] {
        fw::position::PositionSnapshot snapshot{};
        assert(fw::gnss::copyLatest(snapshot) == fw::data::ReadStatus::Ok);
        return snapshot;
    };
    const auto last = copyPosition();
    assert(last.revision == 4 && last.value.valid && last.value.motionValid);
    const unsigned long committed = currentMillis;
    currentMillis = committed + fw::gnss::kFixMaxAgeMs;
    runGps(2);
    // Exactly at the limit the fix is still current: nothing republished.
    assert(copyPosition().revision == 4);
    currentMillis = committed + fw::gnss::kFixMaxAgeMs + 1;
    runGps(2);
    const auto aged = copyPosition();
    assert(aged.revision == 5 && aged.publishedMs == currentMillis);
    assert(!aged.value.valid && !aged.value.altitudeValid);
    assert(!aged.value.qualityValid && !aged.value.motionValid);
    // Date and time keep their own validity; the values themselves stay.
    assert(aged.value.timeValid && aged.value.dateValid && aged.value.latitude == 48.1173);
    assert(aged.value.locationSeq == last.value.locationSeq);
    // Further passes do not republish the same aged state.
    currentMillis += 60000;
    runGps(3);
    assert(copyPosition().revision == 5);
    assert(nmeaLines.size() == 5);
    assert(clockSyncs == 1);

    // A new time without a new date cannot borrow the previous RMC date.
    gnssClient.input += tcp;
    runGps(1);
    assert(clockSyncs == 1);
    gnssClient.input += rmc;
    runGps(1);
    assert(clockSyncs == 2);
    // Discard an update during the cooldown, even if the receiver then stops.
    currentMillis += 1000;
    gnssClient.input += rmc;
    runGps(1);
    currentMillis += 10000;
    runGps(1);
    assert(clockSyncs == 2);
    gnssClient.input += rmc;
    runGps(1);
    assert(clockSyncs == 3);

    // A new connection to the same host starts mid-line. Neither the parser
    // nor the terminal may concatenate the fragments across connections.
    const auto prior = copyPosition();
    const auto lines = nmeaLines.size();
    const auto accepted = gps.passedChecksum();
    unsigned pass = 0;
    beforeBurst = [&] {
        switch (++pass)
        {
        case 1: gnssClient.input += tcp.substr(0, 45); break;
        case 2: gnssClient.online = false; break;
        case 3: gnssClient.input += tcp.substr(45); break;
        case 4:
            assert(gnssClient.connections.size() == 1);
            assert(nmeaLines.size() == lines && gps.passedChecksum() == accepted);
            assert(copyPosition().revision == prior.revision);
            gnssClient.input += tcp;
            break;
        }
    };
    runGps(4);
    beforeBurst = {};
    assert(nmeaLines.size() == lines + 1 && nmeaLines.back() == tcp);
    assert(gps.passedChecksum() == accepted + 1);
    assert(copyPosition().value.locationSeq == prior.value.locationSeq + 1);

    // Simulate a blocking connect() past the fix deadline, then a failed
    // connection followed by a five-second retry interval across millis wrap.
    constexpr uint32_t start = UINT32_MAX - 12000;
    currentMillis = start;
    gnssClient.input += tcp;
    pass = 0;
    beforeBurst = [&] {
        switch (++pass)
        {
        case 2:
            currentMillis = start + 9000;
            gnssClient.online = false;
            gnssClient.failConnect = true;
            gnssClient.onConnect = [&] {
                currentMillis = start + 10000;
                assert(copyPosition().value.valid);
                currentMillis = start + 10001;
                fw::position::PositionSnapshot snapshot{};
                assert(fw::gnss::capturePosition(snapshot) == fw::data::ReadStatus::Ok);
                assert(!snapshot.value.valid && !snapshot.value.altitudeValid);
                assert(!copyPosition().value.qualityValid);
                assert(fw::gnss::fixQuality().satellites == 0);
            };
            break;
        case 3:
            gnssClient.onConnect = {};
            gnssClient.failConnect = false;
            assert(!copyPosition().value.valid && gnssClient.connections.size() == 2);
            currentMillis = start + 15000;
            break;
        case 4:
            assert(gnssClient.connections.size() == 2);
            currentMillis = start + 15001;
            break;
        case 5:
            assert(gnssClient.online && gnssClient.connections.size() == 3);
            gnssClient.input += tcp;
            break;
        }
    };
    runGps(5);
    beforeBurst = {};
    assert(copyPosition().value.valid);

    // Empty terms in an otherwise accepted RMC retain staged TinyGPS++
    // fields. Neither those nor a later GGA supply a missing half of UTC.
    const auto clockFrame = [](const char *time, const char *date) {
        return nmeaFrame(std::string("GNRMC,") + time + ",V,,,,,,," + date + ",,,N");
    };
    const auto midnight = nmeaFrame("GNGGA,000000,,,,,0,00,99.99,,,,,,");
    const auto syncs = clockSyncs;
    currentMillis += 60000;
    gnssClient.input += clockFrame("235959.125", "311226") + midnight;
    runGps(1);
    assert(clockSyncs == syncs + 1 && synced.Hour == 23 && synced.Minute == 59 && synced.Second == 59);
    assert(synced.Year == 2026 - 1970 && synced.Month == 12 && synced.Day == 31);
    currentMillis += 60000;
    for (const auto &invalid : {clockFrame("", ""), clockFrame("", "010127"),
                                clockFrame("000000", ""), clockFrame("00000", "010127"),
                                clockFrame("000000.", "010127"), clockFrame("000000.1A", "010127"),
                                clockFrame("240000", "010127"), clockFrame("000060", "010127"),
                                clockFrame("000000", "290227"), clockFrame("000000", "001227"),
                                clockFrame("000000", "321227"), clockFrame("000000", "011327"),
                                clockFrame("000000", "0101A7")})
    {
        gnssClient.input += invalid + midnight;
        runGps(1);
        assert(clockSyncs == syncs + 1);
    }
    auto corrupt = clockFrame("000000", "010127");
    corrupt[corrupt.size() - 2] ^= 1;
    gnssClient.input += corrupt;
    runGps(1);
    assert(clockSyncs == syncs + 1);
    gnssClient.input += clockFrame("000000", "010127");
    runGps(1);
    assert(clockSyncs == syncs + 2 && synced.Hour == 0 && synced.Minute == 0 && synced.Second == 0);
    assert(synced.Year == 2027 - 1970 && synced.Month == 1 && synced.Day == 1);
    currentMillis += 10000;
    gnssClient.input += clockFrame("000010", "290228");
    runGps(1);
    assert(clockSyncs == syncs + 3 && synced.Month == 2 && synced.Day == 29);

    // A truncated frame has staged course, time and date before checksum.
    // Keep the good publication during reconnect. Never commit those terms
    // when the new connection supplies empty fields.
    currentMillis += 10000;
    gnssClient.input += tcp;
    runGps(1);
    const auto previous = copyPosition();
    const auto previousSyncs = clockSyncs;
    pass = 0;
    beforeBurst = [&] {
        switch (++pass)
        {
        case 1: gnssClient.input += "$GPRMC,211100,A,4807.038,N,01131.000,E,13.0,321.0,251226,"; break;
        case 2: gnssClient.online = false; break;
        case 3:
            assert(gnssClient.online && copyPosition().revision == previous.revision);
            assert(copyPosition().value.valid);
            gnssClient.input += clockFrame("", "");
            break;
        case 4:
            assert(!copyPosition().value.timeValid && !copyPosition().value.dateValid);
            assert(clockSyncs == previousSyncs);
            gnssClient.input += nmeaFrame("GPRMC,123620,A,4807.038,N,01131.000,E,0.0,,271226,,,A");
            break;
        case 5:
            assert(copyPosition().value.valid && !copyPosition().value.motionValid);
            assert(copyPosition().value.courseDeg == 0);
            gnssClient.input += rmc;
            break;
        }
    };
    runGps(5);
    beforeBurst = {};
    assert(copyPosition().value.motionValid && copyPosition().value.courseDeg == 84.4);
    assert(copyPosition().value.locationSeq == previous.value.locationSeq + 2);
    gnssClient.input += nmeaFrame("GPGGA,123622,,,,,1,,,,M,46.9,M,,");
    runGps(1);
    const auto incomplete = copyPosition();
    assert(!incomplete.value.valid && !incomplete.value.qualityValid && !incomplete.value.altitudeValid);
    gnssClient.input += tcp;
    runGps(1);
    assert(copyPosition().value.valid && copyPosition().value.qualityValid && copyPosition().value.altitudeValid);

    // A successful handshake followed by immediate EOF must respect the
    // same cooldown as a failure. A connected stream is readable at once.
    const auto attempts = gnssClient.connections.size();
    const auto sequence = copyPosition().value.locationSeq;
    constexpr uint32_t connectAt = UINT32_MAX - 2500;
    pass = 0;
    beforeBurst = [&] {
        ++pass;
        if (pass <= 100)
        {
            currentMillis = connectAt + (pass - 1) * 10;
            gnssClient.online = false;
        }
        else if (pass == 101)
        {
            assert(gnssClient.connections.size() == attempts + 1);
            currentMillis = connectAt + 4999;
        }
        else if (pass == 102)
        {
            assert(gnssClient.connections.size() == attempts + 1);
            currentMillis = connectAt + 5000;
        }
        else
        {
            assert(gnssClient.online && gnssClient.connections.size() == attempts + 2);
            currentMillis = connectAt + 5010;
            gnssClient.input += tcp;
        }
    };
    runGps(103);
    beforeBurst = {};
    assert(copyPosition().value.locationSeq == sequence + 1);
}
#endif

static void testGnssFullLine()
{
    configureUarts();
    config.uart1_enable = true;
    publish();
    markActive(1);
    Serial1.input = "$" + std::string(198, 'X') + "\r";
    runGps(1);
    assert(nmeaLines.size() == 1 && nmeaLines[0] == Serial1.input);

    // A page closes mid-sentence. Resume inside another sentence, then
    // recover on the next complete one without losing input to TinyGPS++.
    const std::string good = "$NEW,0123456789\r";
    unsigned pass = 0;
    beforeBurst = [&] {
        switch (++pass)
        {
        case 1: Serial1.input += "$OLD,012345"; break;
        case 2:
            watchingNmea = false;
            Serial1.input += "6789\r$MISSED,";
            break;
        case 3:
            watchingNmea = true;
            Serial1.input += "01234567890123\r";
            break;
        case 4: Serial1.input += good; break;
        case 5: Serial1.input += "$" + std::string(225, 'X') + "\r"; break;
        case 6: Serial1.input += "$TRUNCATED,012345" + good; break;
        }
    };
    runGps(6);
    beforeBurst = {};
    assert(gnssBytes == Serial1.input);
    assert(nmeaLines.size() == 3 && nmeaLines[1] == good && nmeaLines[2] == good);
}

static void testGnssEffectiveBaud()
{
    configureUarts();
    config.uart1_enable = true;
    config.uart1_baudrate = 0;
    publish();
    markActive(1);
    Serial1.baud = 38400;
    currentMillis = 1;
    runGps(1);
    assert(logs.back().find("38400 bps") != std::string::npos);
}

static void testGnssStartRace()
{
    configureUarts();
    strcpy(config.gnss_at_command, "AT");
    failTaskCreate = true;
    assert(!gnssEnsureTask());
    assert(taskStarts == 1 && !gnssTaskHandle() && Serial1.begins == 1);
    assert(Serial1.output.empty());
    failTaskCreate = false;
    onTaskCreate = [] {
        assert(!gnssTaskHandle() && !gnssEnsureTask());
        gnssStartTask();
        runGps(0);
    };
    gnssStartTask();
    assert(gnssEnsureTask());
    assert(taskStarts == 2 && gnssTaskHandle() == &taskStarts && Serial1.begins == 1);
    assert(Serial1.output == "AT\r\n");

    // Once the reader has completed startup, a later request still prepares
    // the selected UART synchronously without creating another task.
#if SOC_UART_NUM > 2
    config.gnss_channel = 3;
    publish();
    gnssStartTask();
    assert(!config.uart2_enable && Serial2.begins == 1);
#else
    config.uart1_enable = false;
    publish();
    gnssStartTask();
    assert(!config.uart1_enable && Serial1.begins == 1);
#endif
    assert(taskStarts == 2 && Serial1.output == "AT\r\n");
}

static void configureWeather()
{
    config.wx_timestamp = false;
    config.wx_gps = false;
    config.wx_lat = 13.0F;
    config.wx_lon = 100.0F;
    config.wx_alt = 0.0F;
    config.wx_path = 0;
    config.wx_ssid = 0;
    strcpy(config.wx_mycall, "N0CALL");
    config.wx_object[0] = 0;
    strcpy(config.wx_comment, "WX");
    memset(config.wx_sensor_enable, 0, sizeof(config.wx_sensor_enable));
    memset(config.wx_sensor_ch, 0, sizeof(config.wx_sensor_ch));
    memset(config.wx_sensor_avg, 0, sizeof(config.wx_sensor_avg));

    unsigned channel = 0;
    for (const auto &reading : std::vector<std::pair<unsigned, double>>{
             {0, 180}, {1, 16.1}, {2, 20}, {3, 20}, {4, 0}, {7, 60}, {8, 1013.0}})
    {
        sen[channel].visable = true;
        sen[channel].sample = reading.second;
        config.wx_sensor_enable[reading.first] = true;
        config.wx_sensor_ch[reading.first] = ++channel;
    }
}

static constexpr char expectedRaw[] = "180/010g012t068r000p...P...h60b10130T3400H600";
static constexpr char expectedJson[] =
    "{\"timeStamp\":\"1700000000\",\"windCourse\":\"180\",\"windSpeed\":\"16.1\","
    "\"windGust\":\"20.0\",\"Temperature\":\"20.00\",\"Humidity\":\"60.0\",\"Barometric\":\"1013.00\"}";

// One scheduled cycle through the report owner; returns the TNC2 text.
static std::string runReport()
{
    const auto attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.sensorsReady() && attempt.positioned && attempt.length);
    return attempt.frame->text;
}

// The legacy facades project the latest cycle without advancing it.
static void checkRaw()
{
    char out[500];
    int length = getRawWx(out);
    if (strcmp(out, expectedRaw) != 0)
        fprintf(stderr, "Actual raw WX: %s\n", out);
    assert(strcmp(out, expectedRaw) == 0 && length == strlen(expectedRaw));
}

static void checkJson()
{
    char out[500];
    int length = getWxJson(out, false);
    if (strcmp(out, expectedJson) != 0)
        fprintf(stderr, "Actual JSON WX: %s\n", out);
    assert(strcmp(out, expectedJson) == 0 && length == strlen(expectedJson));
}

static void checkObject()
{
    assert(runReport() == std::string("N0CALL>APE32L:;WX-OBJ   *142213z1300.00N/10000.00E_") + expectedRaw + "WX");
}

static void testWeatherWire()
{
    configureWeather();
    assert(runReport() == std::string("N0CALL>APE32L:!1300.00N/10000.00E_") + expectedRaw + "WX");
    checkRaw();
    checkJson();

    strcpy(config.wx_object, "WX-OBJ");
    checkObject();
    // The time stamp of the object does not stay.
    config.wx_object[0] = 0;
    assert(runReport() == std::string("N0CALL>APE32L:!1300.00N/10000.00E_") + expectedRaw + "WX");
    config.wx_timestamp = true;
    assert(runReport() == std::string("N0CALL>APE32L:@142213z1300.00N/10000.00E_") + expectedRaw + "WX");

    // SAT and HDOP come from the same GNSS publication as the position.
    config.wx_gps = true;
    weatherFix = {};
    weatherFix.value = fw::position::fixed(13.0, 100.0, 40.0);
    weatherFix.value.quality = {6, 499};
    runReport();
    assert(mslAltitude == 0.0F); // placeholder SAT/HDOP is not a reading
    weatherFix.value.qualityValid = true;
    weatherFix.value.quality = {0, 0};
    runReport();
    assert(mslAltitude == 0.0F);
    weatherFix.value.quality = {5, 499};
    runReport();
    assert(mslAltitude == 0.0F);
    weatherFix.value.quality = {6, 500};
    runReport();
    assert(mslAltitude == 0.0F);
    weatherFix.value.quality = {6, 499};
    runReport();
    assert(mslAltitude == 40.0F);
    weatherFix.value.quality = {0, 9999};
    weatherFix.value.altitudeCm = 6000;
    runReport();
    assert(mslAltitude == 40.0F);
    config.wx_gps = false;
    config.wx_alt = 60.0F;
    runReport();
    assert(mslAltitude == 60.0F);
    weatherFix = {};
}

static void whileEditing(const std::function<void()> &work,
                         const std::function<void()> &beforeUnlock,
                         const std::function<void(const Configuration &)> &verifySnapshot)
{
    Edit edit;
    assert(edit);
    bool finished = false;
    std::thread worker([&] {
        work();
        std::lock_guard<std::mutex> lock(mock::dataMutex->mutex);
        finished = true;
        mock::dataMutex->changed.notify_all();
    });
    {
        std::unique_lock<std::mutex> lock(mock::dataMutex->mutex);
        mock::dataMutex->changed.wait(lock, [&] {
            return mock::dataMutex->infiniteWaiting || finished;
        });
        assert(mock::dataMutex->infiniteWaiting && !finished);
    }
    beforeUnlock();
    inspectSnapshot = [&](const Configuration &snapshot) {
        // Let the pending writer modify live settings while the save backend
        // holds its immutable snapshot.
        std::unique_lock<std::mutex> lock(mock::dataMutex->mutex);
        mock::dataMutex->changed.wait(lock, [&] { return finished; });
        verifySnapshot(snapshot);
    };
    assert(edit.save());
    inspectSnapshot = {};
    worker.join();
}

static void testUartContention()
{
    configureUarts();
    config.gnss_channel = 1;
    publish();
    whileEditing(gnssPrepareUart, [] {
        config.gnss_channel = 2;
        config.uart1_baudrate = 19200;
    }, [](const Configuration &saved) {
        assert(saved.gnss_channel == 2 && saved.uart1_baudrate == 19200);
        assert(!saved.uart1_enable);
    });
    assert(!config.uart1_enable && Serial1.begins == 1 && Serial0.begins == 0);
    assert(Serial1.baud == 19200);
}

static void testWeatherContention()
{
    configureWeather();
    strcpy(config.wx_object, "WX-OBJ");
    {
        // A held edit makes the plan capture fail at once: no report, no copy
        // of sensors. The facades return empty output.
        Edit edit;
        assert(edit);
        std::thread worker([] {
            assert(!fw::aprs::prepareWeatherReport().planned);
            char out[500];
            assert(!getRawWx(out) && !out[0]);
            assert(!getWxJson(out, false) && !out[0]);
        });
        worker.join();
    }
    checkObject();
}

static void editComment()
{
    Edit edit;
    assert(edit);
    strcpy(config.wx_comment, "NEW");
}

// A trial of signed commands starts only while the settings are the saved ones.
static bool trialStarts()
{
    const bool started = fw::settings::lockIfSaved();
    fw::settings::unlockSaves();
    return started;
}

static void testWeatherKeepsSettings()
{
    configureWeather();
    strcpy(config.wx_object, "WX-OBJ");
    inspectSnapshot = [](const Configuration &) {};
    assert(fw::settings::save() && trialStarts());
    checkObject();
    checkRaw();
    checkJson();
    assert(trialStarts());
}

static void testGnssKeepsSettings()
{
    configureUarts();
    publish();
    inspectSnapshot = [](const Configuration &) {};
    assert(fw::settings::save() && trialStarts());
    gnssPrepareUart();
    assert(Serial1.begins == 1 && trialStarts());
}

static void testUartInterleaving()
{
    configureUarts();
    onBegin = [] {
        Edit edit;
        assert(edit);
        config.gnss_channel = 1;
        config.uart1_baudrate = 19200;
        config.uart1_rx_gpio = 5;
    };
    gnssPrepareUart();
    assert(!config.uart1_enable && !config.uart0_enable && !config.uart2_enable);
    assert(Serial1.begins == 1 && Serial1.baud == 38400 && Serial1.rx == 44);
}

static void testWeatherInterleaving()
{
    // An edit made while the report is formatted is kept, for the next one.
    configureWeather();
    nextFormat = editComment;
    const std::string report = runReport();
    assert(report.substr(report.size() - 2) == "WX" && !strcmp(config.wx_comment, "NEW"));
    configureWeather();
    nextFormat = editComment;
    checkJson();
    assert(!strcmp(config.wx_comment, "NEW"));
}

static void testNoMutex()
{
    configureUarts();
    strcpy(config.gnss_at_command, "AT");
    sendGnssBootCommand();
    assert(Serial1.output.empty());
    gnssPrepareUart();
    assert(!config.uart1_enable && Serial1.begins == 1);
    Serial1.input = "$READONLY,0123456789\r";
    runGps(1);
    assert(gnssBytes == Serial1.input);
    assert(Serial1.output == "AT\r\n");

    configureWeather();
    runReport();
    checkRaw();
    checkJson();
    strcpy(config.wx_object, "WX-OBJ");
    checkObject();
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    std::string mode = argv[1];
    mock::failMutex = mode == "no_mutex" || mode == "gnss_start_no_mutex_race";
    assert(fw::settings::initialize() != mock::failMutex);
    if (mode == "wire")
    {
        testUartWire();
        testWeatherWire();
    }
    else if (mode == "uart_contention")
        testUartContention();
    else if (mode == "wx_contention")
        testWeatherContention();
    else if (mode == "uart_interleaving")
        testUartInterleaving();
    else if (mode == "wx_interleaving")
        testWeatherInterleaving();
    else if (mode == "wx_keeps_settings")
        testWeatherKeepsSettings();
    else if (mode == "gnss_keeps_settings")
        testGnssKeepsSettings();
    else if (mode == "no_mutex")
        testNoMutex();
    else if (mode == "gnss_failure")
        testGnssFailure();
    else if (mode == "gnss_commands")
        testGnssCommands();
    else if (mode == "gnss_burst")
        testGnssBurst();
    else if (mode == "gnss_start_race")
        testGnssStartRace();
    else if (mode == "gnss_role_edit")
        testGnssRoleEdit();
    else if (mode == "gnss_tnc_mode_edit")
        testGnssTncModeEdit();
    else if (mode == "gnss_start_begin_race")
        testGnssStartDuringBegin();
    else if (mode == "gnss_start_no_mutex_race")
        testGnssStartDuringBegin();
    else if (mode == "gnss_start_channel_begin")
        testGnssChannelDuringStart(false);
    else if (mode == "gnss_start_channel_create")
        testGnssChannelDuringStart(true);
    else if (mode == "gnss_start_channel_command")
        testGnssChannelDuringCommand();
    else if (mode == "gnss_start_continuous")
        testGnssContinuousStartRequests();
    else if (mode == "gnss_tcp_transition")
        testGnssTcpTransition();
    else if (mode == "gnss_bounded_input")
        testGnssBoundedInput();
    else if (mode == "gnss_tcp_peer")
        testGnssTcpPeer();
#ifdef GNSS_QUALITY_TEST
    else if (mode == "gnss_quality")
    {
        assert(fw::gnss::initializePositions());
        mock::trackedSecondaryMutex = mock::secondaryMutex;
        assert(mock::trackedSecondaryMutex);
        testGnssQuality();
    }
#endif
    else if (mode == "gnss_full_line")
        testGnssFullLine();
    else if (mode == "gnss_effective_baud")
        testGnssEffectiveBaud();
    else
        std::abort();
    printf("Settings writers %s passed (UARTs=%d)\n", argv[1], SOC_UART_NUM);
}
