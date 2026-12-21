#include "gnss/task.h"
#include "gnss/quality.h"
#include "quality_internal.h"

#include "app/tasks.h"
#include "bus/uart.h"
#include "config_persistence.h"
#include "main.h"
#include "web/gnss.h"
#include <ESPAsyncWebServer.h>
#include <TimeLib.h>
#include <TinyGPS++.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <sys/time.h>

#ifdef PCF85063
#include "pcf85063.h"
#endif

// The application defines the client to preserve startup order.
extern WiFiClient gnssClient;

unsigned long timerGPS, timerGPS_old;
bool firstGpsTime = true;
time_t startTime = 0;

// NMEA lines pushed to the GNSS terminal (diagnostics)
unsigned long gnssNmeaSent = 0;

time_t setGpsTime()
{
    time_t time;
    tmElements_t timeinfo;
    if (gps.time.isValid())
    {
        timeinfo.Year = (gps.date.year()) - 1970;
        timeinfo.Month = gps.date.month();
        timeinfo.Day = gps.date.day();
        timeinfo.Hour = gps.time.hour();
        timeinfo.Minute = gps.time.minute();
        timeinfo.Second = gps.time.second();
        time_t timeStamp = makeTime(timeinfo);
        time = timeStamp + config.timeZone * SECS_PER_HOUR;
        setTime(time);
        // setTime(timeinfo.Hour,timeinfo.Minute,timeinfo.Second,timeinfo.Day, timeinfo.Month, timeinfo.Year);
        return time;
    }
    return 0;
}

time_t getGpsTime()
{
    time_t time;
    tmElements_t timeinfo;
    if (gps.time.isValid())
    {
        timeinfo.Year = (gps.date.year()) - 1970;
        timeinfo.Month = gps.date.month();
        timeinfo.Day = gps.date.day();
        timeinfo.Hour = gps.time.hour();
        timeinfo.Minute = gps.time.minute();
        timeinfo.Second = gps.time.second();
        time_t timeStamp = makeTime(timeinfo);
        time = timeStamp + config.timeZone * SECS_PER_HOUR;
        return time;
    }
    return 0;
}

unsigned long gnssTimeInterval = 0;

static void gnssPrepareUart();

namespace {

using fw::bus::SerialEndpoint;
using fw::bus::SerialRole;
using fw::bus::UartDirection;
using fw::settings::SerialSettings;

portMUX_TYPE taskStartMux = portMUX_INITIALIZER_UNLOCKED;
bool taskStarting = false;
bool startupPrepareRequested = false;
bool isSerialChannel(int channel)
{
    return channel >= 1 && channel <= 3;
}

const char *gnssPortName(int channel)
{
    return channel >= 0 && channel < 5 ? GNSS_PORT[channel] : "NONE";
}

void admitReadOnlyGnssUart(SerialSettings &settings)
{
    const int channel = settings.gnssChannel;
    // Read-only boot settings cannot record a successful on-demand start.
    // The bus owner still requires a ready GNSS reservation for every borrow.
    if (channel >= 2 && channel <= 3 && !settings.uart[channel - 1].enabled &&
        !fw::settings::editsAvailable())
        settings.uart[channel - 1].enabled = true;
}

bool sendGnssCommand(bool boot)
{
    SerialSettings settings;
    char command[sizeof(config.gnss_at_command)];
    {
        fw::settings::Edit edit;
        if (!edit && fw::settings::editsAvailable())
            return false;
        settings = fw::settings::serialSettings();
        if (!isSerialChannel(settings.gnssChannel))
            return false;
        memcpy(command, config.gnss_at_command, sizeof(command));
        command[sizeof(command) - 1] = '\0';
    }

    // Keep the original boot substring and task startup prefix predicates.
    if (boot ? strstr("AT", command) == nullptr : strncmp(command, "AT", 2) != 0)
        return false;

    admitReadOnlyGnssUart(settings);
    const auto port = fw::bus::serialPort(settings, SerialRole::Gnss, UartDirection::Tx);
    if (!port)
        return false;
    if (!boot)
        log_d("GNSS send AT command to %s: %s", gnssPortName(settings.gnssChannel), command);
    port.stream->println(command);
    return true;
}

// Coalesce requests made by another setup/Web caller during startup. Only
// the startup owner may prepare until the new task has taken over.
bool takeStartupPrepareRequest()
{
    portENTER_CRITICAL(&taskStartMux);
    const bool requested = startupPrepareRequested;
    startupPrepareRequested = false;
    portEXIT_CRITICAL(&taskStartMux);
    return requested;
}

// Complete at most one pending preparation per step. If a request arrives
// while preparing or sending the command, the regular task loop gets another
// step without delaying reception indefinitely. Send the startup command once.
bool advanceGnssStartup(bool &commandSent)
{
    if (takeStartupPrepareRequest())
        gnssPrepareUart();
    if (!commandSent)
        commandSent = sendGnssCommand(false);

    portENTER_CRITICAL(&taskStartMux);
    const bool pending = startupPrepareRequested;
    if (!pending)
        taskStarting = false;
    portEXIT_CRITICAL(&taskStartMux);
    return pending;
}

// At -Os both ESP32 targets otherwise add a call for every NMEA byte.
[[gnu::always_inline]]
inline void encodeGnssByte(char c)
{
    if (gps.encode(c))
        fw::gnss::updateFixQuality(gps);
}

// A sentence already in progress belongs to its original source. Skip a new
// source's partial sentence before feeding TinyGPS++ or the NMEA terminal.
int firstGnssByte(Stream &stream, bool &awaitSentenceStart)
{
    int c = stream.available() ? stream.read() : -1;
    if (awaitSentenceStart)
    {
        while (c >= 0 && c != '$')
            c = stream.available() ? stream.read() : -1;
        if (c == '$')
            awaitSentenceStart = false;
    }
    return c;
}

} // namespace

void taskGPS(void *pvParameters)
{
    int c;
    static unsigned long gnssStatusInterval = 0;
    log_d("GNSS Init");
#ifdef STRIP_PIN
    log_d("GNSS position LED: blue 100 ms on GPIO %d", STRIP_PIN);
#endif
    // Keep the original 200-byte payload capacity plus the NUL required
    // by the WebSocket text API.
    static char nmea[201];
    int nmea_idx = 0;
    memset(nmea, 0, sizeof(nmea));

    bool startupCommandSent = false;
    bool startupPending = advanceGnssStartup(startupCommandSent);
    SerialEndpoint previousSource = SerialEndpoint::Disabled;
    bool awaitSentenceStart = false;
    for (;;)
    {
        timerGPS = micros() - timerGPS_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerGPS_old = micros();

        if (startupPending)
            startupPending = advanceGnssStartup(startupCommandSent);

        auto settings = fw::settings::serialSettings();
        admitReadOnlyGnssUart(settings);
        const int channel = settings.gnssChannel;
        const auto port = isSerialChannel(channel)
            ? fw::bus::serialPort(settings, SerialRole::Gnss, UartDirection::Rx)
            : fw::bus::SerialPort{};
        const auto source = port ? port.endpoint :
            (channel == 4 ? SerialEndpoint::Tcp : SerialEndpoint::Disabled);
        if (source != previousSource)
        {
            nmea_idx = 0;
            memset(nmea, 0, sizeof(nmea));
            if (previousSource != SerialEndpoint::Disabled)
                awaitSentenceStart = true;
            previousSource = source;
        }

        if (channel != 0)
        {
            if (port)
            {
                Stream &stream = *port.stream;
                for (c = firstGnssByte(stream, awaitSentenceStart);
                     c >= 0; c = stream.available() ? stream.read() : -1)
                {
                    encodeGnssByte((char)c);
                    // Only build/forward NMEA lines while somebody is
                    // watching the GNSS terminal. The old webServiceBegin
                    // gate kept the terminal empty whenever the web service
                    // had not been started yet.
                    if (ws_gnss.enabled() && !ws_gnss.getClients().isEmpty())
                    {
                        if (nmea_idx >= static_cast<int>(sizeof(nmea) - 1))
                        {
                            nmea_idx = 0;
                            memset(nmea, 0, sizeof(nmea));
                        }
                        else
                        {
                            nmea[nmea_idx++] = (char)c;
                            if ((char)c == '\r' || (char)c == '\n')
                            {
                                if (nmea_idx > 10)
                                {
                                    handle_ws_gnss(nmea, nmea_idx);
                                    gnssNmeaSent++;
                                }
                                nmea_idx = 0;
                                memset(nmea, 0, sizeof(nmea));
                                vTaskDelay(1 / portTICK_PERIOD_MS);
                                break;
                            }
                        }
                    }
                }
            }
            else if (channel == 4)
            { // TCP
                if (WiFi.isConnected())
                {
                    if (!gnssClient.connected())
                    {
                        IPAddress ip;
                        ip.fromString(config.gnss_tcp_host);
                        gnssClient.connect(ip, config.gnss_tcp_port, 5000);
                        log_d("GNSS TCP ReConnect to %s:%d", config.gnss_tcp_host, config.gnss_tcp_port);
                        delay(5000);
                    }
                    else
                    {
                        for (c = firstGnssByte(gnssClient, awaitSentenceStart);
                             c >= 0; c = gnssClient.available() ? gnssClient.read() : -1)
                        {
                            encodeGnssByte(c);
                            if (ws_gnss.enabled() && !ws_gnss.getClients().isEmpty())
                            {
                                if (nmea_idx >= static_cast<int>(sizeof(nmea) - 1))
                                {
                                    nmea_idx = 0;
                                    memset(nmea, 0, sizeof(nmea));
                                }
                                else
                                {
                                    nmea[nmea_idx++] = c;
                                    if (c == '\r' || c == '\n')
                                    {
                                        if (nmea_idx > 10)
                                        {
                                            handle_ws_gnss(nmea, nmea_idx);
                                            gnssNmeaSent++;
                                        }
                                        nmea_idx = 0;
                                        memset(nmea, 0, sizeof(nmea));
                                    }
                                }
                            }
                        }
                    }
                }
            }

#ifdef STRIP_PIN
            // Every received position sentence blinks the RGB LED blue for
            // 100 ms. Non-blocking, so the NMEA stream is never paused; the
            // sentencesWithFix counter is used because TinyGPS++ isUpdated()
            // flags are cleared by any other read of the same field.
            static uint32_t gnssFixSentences = 0;
            static uint32_t gnssLedOffAt = 0;
            uint32_t fixSentences = gps.sentencesWithFix();
            if (fixSentences != gnssFixSentences)
            {
                gnssFixSentences = fixSentences;
                if (gps.location.isValid())
                {
                    LED_Status(0, 0, 155);
                    gnssLedOffAt = millis() + 100;
                }
            }
            if (gnssLedOffAt && (int32_t)(millis() - gnssLedOffAt) >= 0)
            {
                LED_Status(0, 0, 0);
                gnssLedOffAt = 0;
            }
#endif

            // Reception diagnostics, so "no fix" problems can be told apart:
            // no bytes at all = wiring/baud/UART disabled, bytes but checksum
            // errors = wrong baud or noise, good checksums but no fix = antenna
            // or sky view.
            if (millis() > gnssStatusInterval)
            {
                gnssStatusInterval = millis() + 30000;
                const char *gnssName = gnssPortName(channel);
                int8_t gnssRxPin = -1;
                unsigned long gnssBaudRate = 9600;
                if (port)
                {
                    const auto &uart = settings.uart[channel - 1];
                    gnssRxPin = uart.rx;
                    gnssBaudRate = port.effectiveBaud;
                }
                log_d("GNSS %s ch=%d chars=%lu sentences=%lu fix=%lu bad=%lu sat=%d sent=%lu lat=%.5f lon=%.5f",
                      gnssName, channel, (unsigned long)gps.charsProcessed(),
                      (unsigned long)gps.passedChecksum(), (unsigned long)gps.sentencesWithFix(),
                      (unsigned long)gps.failedChecksum(), (int)fw::gnss::fixQuality().satellites,
                      gnssNmeaSent, gps.location.lat(), gps.location.lng());
                if (gps.charsProcessed() == 0)
                    log_e("GNSS: no data on %s (RX GPIO %d, %lu bps) - check the module TX wire, the baud rate and that this UART is enabled",
                          gnssName, gnssRxPin, gnssBaudRate);
            }

            if (gps.time.isValid())
            {
                if (gps.time.isUpdated())
                {
                    if (millis() > gnssTimeInterval)
                    {
                        gnssTimeInterval = millis() + 10000;
                        time_t nowTime;
                        time_t timeGps = getGpsTime(); // Local gps time
                        time(&nowTime);
                        int tdiff = abs(timeGps - nowTime);
                        if (timeGps > 1700000000 && tdiff > 2) // && timeGps < 2347462800)
                        {
                            setTime(timeGps);
                            time_t rtc = timeGps - (config.timeZone * SECS_PER_HOUR);
                            timeval tv = {rtc, 0};
                            timezone tz = {static_cast<int>(config.timeZone * SECS_PER_HOUR), 0};
                            settimeofday(&tv, &tz);
#ifdef PCF85063
                            pcf85063SaveSystemTime();
#endif
                            log_d("\nSET GPS Timestamp = %u Year=%d\n", timeGps, year());
                            // firstGpsTime = false;
                            firstGpsTime = false;
                            if (startTime == 0)
                                startTime = timeGps;
                        }
                        // else
                        // {
                        //     startTime = 0;
                        // }
                    }
                }
            }
        }
    }
}

// The bus owner verifies and, for UART1/2, may prepare the GNSS source.
static void gnssPrepareUart()
{
    SerialSettings requested;
    {
        fw::settings::Edit edit;
        if (!edit && fw::settings::editsAvailable())
            return;
        requested = fw::settings::serialSettings();
    }

    const int channel = requested.gnssChannel;
    if (!isSerialChannel(channel))
        return;

    const auto port = fw::bus::prepareGnssUart(requested);
    if (!port)
    {
        log_e("GNSS: %s unavailable (serial status %u)", gnssPortName(channel),
              static_cast<unsigned>(port.status));
        return;
    }

    const auto &uart = requested.uart[channel - 1];
    if (!uart.enabled && channel >= 2)
    {
        fw::settings::Edit edit;
        if (edit)
        {
            const auto current = fw::settings::serialSettings();
            const auto &selected = current.uart[channel - 1];
            // Hardware preparation does not authorize overwriting an edit
            // made while the driver was being opened.
            if (current.gnssChannel == channel && selected.baud == uart.baud &&
                selected.rx == uart.rx && selected.tx == uart.tx &&
                selected.enabled == uart.enabled &&
                current.atChannel == requested.atChannel &&
                current.tncEnabled == requested.tncEnabled &&
                current.tncChannel == requested.tncChannel &&
                current.tncMode == requested.tncMode &&
                current.modbusChannel == requested.modbusChannel &&
                current.pppUart == requested.pppUart)
            {
                if (channel == 2)
                    config.uart1_enable = true;
                else
                    config.uart2_enable = true;
            }
        }
    }

    log_d("GNSS source %s RX=%d TX=%d %lu bps",
          gnssPortName(channel), uart.rx, uart.tx, static_cast<unsigned long>(port.effectiveBaud));
}

void gnssStartTask()
{
    portENTER_CRITICAL(&taskStartMux);
    if (taskStarting)
    {
        startupPrepareRequested = true;
        portEXIT_CRITICAL(&taskStartMux);
        return;
    }
    const bool start = taskGPSHandle == NULL;
    if (start)
        taskStarting = true;
    portEXIT_CRITICAL(&taskStartMux);

    // A channel change can require preparation even with an existing reader.
    gnssPrepareUart();
    if (!start)
        return;

    // Recheck one latest request before creating the task. The task itself
    // handles any further requests that race creation or startup.
    if (takeStartupPrepareRequest())
        gnssPrepareUart();

    const auto result = xTaskCreatePinnedToCore(
        taskGPS,        /* Function to implement the task */
        "taskGPS",      /* Name of the task */
        STACK_TASK_GPS, /* Stack size in byte (ESP-IDF) */
        NULL,           /* Task input parameter */
        5,              /* Priority of the task */
        &taskGPSHandle, /* Task handle. */
        0);             /* Core where the task should run */
    if (result == pdPASS)
    {
        // The task may already have completed startup before this returns.
        log_d("GNSS task started on %s", gnssPortName(fw::settings::serialSettings().gnssChannel));
    }
    else
    {
        portENTER_CRITICAL(&taskStartMux);
        taskGPSHandle = nullptr;
        taskStarting = false;
        startupPrepareRequested = false;
        portEXIT_CRITICAL(&taskStartMux);
        log_e("GNSS task creation failed");
    }
}

void GPS_INIT()
{
    // SerialGPS.begin(config.gnss_baudrate, SERIAL_8N1, config.gnss_rx_gpio, config.gnss_tx_gpio);
    //  SerialGPS.begin(config.gnss_baudrate, EspSoftwareSerial::SWSERIAL_8N1, config.gnss_rx_gpio, config.gnss_tx_gpio);
    // SerialGPS.flush();
    //  while (SerialGPS.available() > 0)
    //      SerialGPS.read();
}

void sendGnssBootCommand()
{
    sendGnssCommand(true);
}
