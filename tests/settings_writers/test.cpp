#include "config.h"
#include "config_persistence.h"
#include "freertos/FreeRTOS.h"

#include <cmath>
#include <cstdarg>
#include <ctime>
#include <functional>
#include <string>
#include <utility>
#include <vector>

using fw::settings::Edit;
using std::isfinite;

struct String : std::string
{
    using std::string::string;
    String(std::string value) : std::string(std::move(value)) {}
    explicit String(int value) : std::string(std::to_string(value)) {}
};

#include "weather.h"

Configuration config;
SensorData sen[SENSOR_NUMBER];
int8_t gnssRxPin = -1;
unsigned long gnssBaudRate = 9600;
const char GNSS_PORT[5][6] = {"NONE", "UART0", "UART1", "UART2", "TCP"};
constexpr unsigned SERIAL_8N1 = 0x800001c;

static std::vector<std::string> logs;
static std::function<void()> nextLog;
static std::function<void()> nextFormat;

static void logMessage(const char *format, ...)
{
    assert(!mock::ownsDataLock);
    char message[256];
    va_list args;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    logs.emplace_back(message);
    if (nextLog)
    {
        auto hook = std::exchange(nextLog, {});
        hook();
    }
}

#define log_e logMessage
#define log_d logMessage

struct HardwareSerial
{
    unsigned begins = 0;
    unsigned long baud = 0;
    int8_t rx = -1;
    int8_t tx = -1;

    void begin(unsigned long speed, unsigned mode, int8_t receive, int8_t transmit)
    {
        assert(!mock::ownsDataLock);
        assert(mode == SERIAL_8N1);
        ++begins;
        baud = speed;
        rx = receive;
        tx = transmit;
    }
};

HardwareSerial Serial0, Serial1;
#if SOC_UART_NUM > 2
HardwareSerial Serial2;
#endif

static void *taskGPSHandle = nullptr;
static unsigned taskStarts = 0;
constexpr unsigned STACK_TASK_GPS = 4096;
static void taskGPS(void *) {}
static void xTaskCreatePinnedToCore(void (*entry)(void *), const char *, unsigned,
                                    void *, unsigned, void **handle, unsigned)
{
    assert(!mock::ownsDataLock && entry == taskGPS);
    ++taskStarts;
    *handle = &taskStarts;
}

#include "gnss.inc"

static int formatMessage(char *dest, const char *format, ...)
{
    assert(!mock::ownsDataLock);
    if (nextFormat)
    {
        auto hook = std::exchange(nextFormat, {});
        hook();
    }
    va_list args;
    va_start(args, format);
    int length = vsprintf(dest, format, args);
    va_end(args);
    return length;
}

static time_t reportTime(time_t *dest)
{
    assert(!mock::ownsDataLock);
    constexpr time_t now = 1700000000;
    if (dest)
        *dest = now;
    return now;
}

static void *checkedCalloc(size_t count, size_t size)
{
    assert(!mock::ownsDataLock);
    return calloc(count, size);
}

#define sprintf formatMessage
#define time reportTime
#define calloc checkedCalloc
#pragma GCC diagnostic push
// Existing formatter warnings unrelated to settings ownership.
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#include "weather.inc"
#pragma GCC diagnostic pop
#undef time

struct
{
    struct { unsigned value() { return 0; } } satellites;
    struct { float hdop() { return 0; } } hdop;
} gps;

static void DD_DDDDDtoDDMMSS(double degrees, int *dd, int *mm, int *ss)
{
    assert(!mock::ownsDataLock);
    *dd = static_cast<int>(std::abs(degrees));
    *mm = 0;
    *ss = 0;
}

static String getTimeStamp()
{
    assert(!mock::ownsDataLock);
    return "201122z";
}

static String getPath(uint8_t)
{
    assert(!mock::ownsDataLock);
    return "WIDE1-1";
}

#include "../../src/aprs/weather_report.inc"
#undef sprintf
#undef calloc

static std::function<void(const Configuration &)> inspectSnapshot;

bool saveConfiguration(const char *filename, const Configuration &snapshot)
{
    assert(!mock::ownsDataLock);
    assert(strcmp(filename, "/default.cfg") == 0 && &snapshot != &config);
    assert(inspectSnapshot);
    inspectSnapshot(snapshot);
    return true;
}
bool loadConfiguration(const char *, Configuration &)
{
    std::abort();
}

static void configureUarts()
{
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
}

static void testUartWire()
{
    configureUarts();
    config.gnss_channel = 0;
    gnssPrepareUart();
    config.gnss_channel = 4;
    gnssPrepareUart();
    assert(logs.empty());

    config.gnss_channel = 1;
    gnssPrepareUart();
    assert(gnssBaudRate == 115200 && gnssRxPin == 3);
    assert(Serial0.begins == 0 && !config.uart0_enable);
    assert(logs.back().find("UART0 is disabled") != std::string::npos);
    config.uart0_enable = true;
    gnssPrepareUart();
    assert(Serial0.begins == 0 && config.uart0_enable);

    config.gnss_channel = 2;
    config.ext_tnc_enable = true;
    config.ext_tnc_channel = 2;
    config.modbus_enable = true;
    config.modbus_channel = 2;
#ifdef PPPOS
    config.ppp_enable = true;
    config.ppp_serial = 1;
#endif
    logs.clear();
    gnssPrepareUart();
    assert(config.uart1_enable && Serial1.begins == 1);
    assert(Serial1.baud == 38400 && Serial1.rx == 44 && Serial1.tx == 43);
    assert(gnssBaudRate == 38400 && gnssRxPin == 44);
    assert(logs[0].find("UART1 is also used by the external TNC") != std::string::npos);
    assert(logs[1].find("UART1 is also used by Modbus") != std::string::npos);
#ifdef PPPOS
    assert(logs[2].find("UART1 is also used by the PPP modem") != std::string::npos);
#endif
    gnssPrepareUart();
    assert(Serial1.begins == 1);

    config.gnss_channel = 3;
    gnssPrepareUart();
#if SOC_UART_NUM > 2
    assert(config.uart2_enable && Serial2.begins == 1);
    assert(Serial2.baud == 9600 && Serial2.rx == 6 && Serial2.tx == 5);
    assert(gnssBaudRate == 9600 && gnssRxPin == 6);
    gnssPrepareUart();
    assert(Serial2.begins == 1);
#else
    assert(!config.uart2_enable);
    assert(gnssBaudRate == 9600 && gnssRxPin == -1);
    assert(logs.back().find("no UART for channel 3") != std::string::npos);
#endif

    config.gnss_channel = 2;
    gnssStartTask();
    gnssStartTask();
    assert(taskStarts == 1 && Serial1.begins == 1);
}

static void configureWeather()
{
    config.wx_flage = 0;
    config.wx_timestamp = false;
    config.wx_gps = false;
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
    String report = wx_report(13.0, 100.0, 0.0, "");
    assert(report == std::string("N0CALL>APE32L:;WX-OBJ   *201122z1300.00N/10000.00E_") + expectedRaw + "WX");
}

static void testWeatherWire()
{
    configureWeather();
    checkRaw();
    assert(config.wx_flage == UINT32_MAX);
    config.wx_flage = 0;
    checkJson();
    assert(config.wx_flage == UINT32_MAX);

    String report = wx_report(13.0, 100.0, 0.0, "");
    assert(report == std::string("N0CALL>APE32L:!1300.00N/10000.00E_") + expectedRaw + "WX");
    assert(!config.wx_timestamp);
    strcpy(config.wx_object, "WX-OBJ");
    checkObject();
    assert(config.wx_timestamp);
    config.wx_object[0] = 0;
    report = wx_report(13.0, 100.0, 0.0, "");
    assert(report == std::string("N0CALL>APE32L:@201122z1300.00N/10000.00E_") + expectedRaw + "WX");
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
    whileEditing(gnssPrepareUart, [] {
        assert(!config.uart1_enable);
        config.gnss_channel = 2;
        config.uart1_baudrate = 19200;
    }, [](const Configuration &saved) {
        assert(saved.gnss_channel == 2 && saved.uart1_baudrate == 19200);
        assert(!saved.uart1_enable && config.uart1_enable);
    });
    assert(config.uart1_enable && Serial1.begins == 1 && Serial0.begins == 0);
    assert(Serial1.baud == 19200 && gnssBaudRate == 19200);
}

static void testWeatherContention()
{
    configureWeather();
    const auto verifyFlags = [](const Configuration &saved) {
        assert(saved.wx_flage == 0 && config.wx_flage == UINT32_MAX);
    };
    whileEditing(checkRaw, [] { assert(config.wx_flage == 0); }, verifyFlags);
    assert(config.wx_flage == UINT32_MAX);
    config.wx_flage = 0;
    whileEditing(checkJson, [] { assert(config.wx_flage == 0); }, verifyFlags);
    assert(config.wx_flage == UINT32_MAX);

    strcpy(config.wx_object, "WX-OBJ");
    whileEditing(checkObject, [] { assert(!config.wx_timestamp); },
                 [](const Configuration &saved) {
                     assert(!saved.wx_timestamp && config.wx_timestamp);
                 });
    assert(config.wx_timestamp);
}

static void editFlags()
{
    Edit edit;
    assert(edit);
    config.wx_flage = 0;
}

static void testUartInterleaving()
{
    configureUarts();
    nextLog = [] {
        Edit edit;
        assert(edit);
        config.gnss_channel = 1;
        config.uart1_baudrate = 19200;
        config.uart1_rx_gpio = 5;
    };
    gnssPrepareUart();
    assert(config.uart1_enable && !config.uart0_enable && !config.uart2_enable);
    assert(Serial1.begins == 1 && Serial1.baud == 38400 && Serial1.rx == 44);
    assert(logs.back().find("GNSS source UART1 (Serial1)") != std::string::npos);
}

static void testWeatherInterleaving()
{
    configureWeather();
    nextFormat = editFlags;
    checkRaw();
    assert(config.wx_flage == 0);
    nextFormat = editFlags;
    checkJson();
    assert(config.wx_flage == 0);
}

static void testNoMutex()
{
    configureUarts();
    gnssPrepareUart();
    assert(!config.uart1_enable && Serial1.begins == 0);

    configureWeather();
    checkRaw();
    assert(config.wx_flage == 0);
    checkJson();
    assert(config.wx_flage == 0);
    strcpy(config.wx_object, "WX-OBJ");
    checkObject();
    assert(!config.wx_timestamp && config.wx_flage == 0);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    std::string mode = argv[1];
    mock::failMutex = mode == "no_mutex";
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
    else if (mode == "no_mutex")
        testNoMutex();
    else
        std::abort();
    printf("Settings writers %s passed (UARTs=%d)\n", argv[1], SOC_UART_NUM);
}
