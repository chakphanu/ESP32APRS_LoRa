#include "gnss/task.h"
#include "gnss/clock.h"
#include "gnss/quality.h"
#include "quality_internal.h"
#include "parser.h"

#include "app/tasks.h"
#include "board/profile.h"
#include "bus/uart.h"
#include "config_persistence.h"
#include "main.h"
#include "millis_timer.h"
#include "web/live.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <new>

// Declared for the GNSS domain only in parser.h.
TinyGPSPlus gps;
WiFiClient gnssClient; // GNSS over TCP.

unsigned long timerGPS, timerGPS_old;
// NMEA lines pushed to the GNSS terminal (diagnostics)
unsigned long gnssNmeaSent = 0;

// From the parser. Only the time sync in taskGPS reads it.
static tmElements_t receiverTime()
{
    tmElements_t time{};
    time.Year = gps.date.year() - 1970;
    time.Month = gps.date.month();
    time.Day = gps.date.day();
    time.Hour = gps.time.hour();
    time.Minute = gps.time.minute();
    time.Second = gps.time.second();
    return time;
}

static TaskHandle_t taskGPSHandle = nullptr;
static MillisTimer gnssTimeTimer;

static void gnssPrepareUart();

namespace {

using fw::bus::SerialEndpoint;
using fw::bus::SerialRole;
using fw::bus::UartDirection;
using fw::settings::SerialSettings;

struct TcpPeer
{
    char host[sizeof(config.gnss_tcp_host)]{};
    uint16_t port = 0;
    uint32_t generation = 0;

    // Copy both fields under one read guard. An edit that races selection
    // defers TCP input to the next pass. No lock crosses network I/O.
    bool refresh(bool &changed)
    {
        const fw::settings::Read read;
        if ((!read && fw::settings::editsAvailable()) || !config.gnss_enable || config.gnss_channel != 4)
            return false;
        changed = port != config.gnss_tcp_port || strncmp(host, config.gnss_tcp_host, sizeof(host)) != 0;
        memcpy(host, config.gnss_tcp_host, sizeof(host));
        host[sizeof(host) - 1] = 0;
        port = config.gnss_tcp_port;
        generation = fw::settings::generation();
        return true;
    }
};

uint32_t gnssFixSentences = 0;

void resetReceiver()
{
    fw::gnss::invalidatePosition();
    gnssFixSentences = 0;
    // TinyGPS++ has no reset API. Restore its boot state in place, including
    // pending fields its constructor leaves untouched. No custom listeners.
    using Parser = decltype(gps);
    gps.~Parser();
    void *storage = &gps;
    memset(storage, 0, sizeof(gps));
    ::new (storage) Parser;
}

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

void admitGnssUart(SerialSettings &settings)
{
    const int channel = settings.gnssChannel;
    // GNSS starts UART1 and UART2 also when they are switched off. The settings stay
    // as they are, and the bus owner requires a ready GNSS reservation for every borrow.
    if (channel >= 2 && channel <= 3)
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

    admitGnssUart(settings);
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
inline void encodeGnssByte(char c, tmElements_t &receivedUtc)
{
    if (!gps.encode(c))
        return;
    fw::gnss::updatePosition(gps);
    // Only RMC commits a date. Consume its update immediately, before a GGA
    // can replace the time (possibly with the next day's time).
    if (gps.date.isUpdated() && gps.time.isUpdated())
        receivedUtc = receiverTime();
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

namespace {
// Only a pixel that announces shows the positions.
void announceFixLed()
{
    if constexpr (fw::board::profile.pixels.announces)
        log_d("GNSS position LED: blue 100 ms on GPIO %d", fw::board::profile.pixels.pin);
}

// Every received position sentence blinks the RGB LED blue for
// 100 ms. Non-blocking, so the NMEA stream is never paused; the
// sentencesWithFix counter is used because TinyGPS++ isUpdated()
// flags are cleared by any other read of the same field.
void blinkOnFix()
{
    if constexpr (fw::board::profile.pixels.announces)
    {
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
    }
}
} // namespace

void taskGPS(void *pvParameters)
{
    int c;
    static MillisTimer gnssStatusTimer;
    log_d("GNSS Init");
    announceFixLed();
    // Keep the original 200-byte payload capacity plus the NUL required
    // by the WebSocket text API.
    static char nmea[201];
    int nmea_idx = 0;
    memset(nmea, 0, sizeof(nmea));

    bool startupCommandSent = false;
    bool startupPending = advanceGnssStartup(startupCommandSent);
    SerialEndpoint previousSource = SerialEndpoint::Disabled;
    TcpPeer peer;
    bool awaitSentenceStart = false;
    for (;;)
    {
        timerGPS = micros() - timerGPS_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerGPS_old = micros();

        if (startupPending)
            startupPending = advanceGnssStartup(startupCommandSent);

        auto settings = fw::settings::serialSettings();
        admitGnssUart(settings);
        const int channel = settings.gnssChannel;
        const auto port = isSerialChannel(channel)
            ? fw::bus::serialPort(settings, SerialRole::Gnss, UartDirection::Rx)
            : fw::bus::SerialPort{};
        const auto source = port ? port.endpoint :
            (channel == 4 ? SerialEndpoint::Tcp : SerialEndpoint::Disabled);
        bool changedPeer = false;
        if (source == SerialEndpoint::Tcp &&
            (previousSource != source || peer.generation != fw::settings::generation()) &&
            !peer.refresh(changedPeer))
        {
            fw::gnss::refreshPositionAge(gps);
            continue;
        }
        if (source != previousSource || changedPeer)
        {
            if (previousSource == SerialEndpoint::Tcp)
                gnssClient.stop();
            nmea_idx = 0;
            memset(nmea, 0, sizeof(nmea));
            if (previousSource != SerialEndpoint::Disabled)
                resetReceiver();
            awaitSentenceStart = true;
            previousSource = source;
        }

        if (channel != 0)
        {
            // No RMC from an earlier pass may survive until the timer is due.
            tmElements_t receivedUtc{};
            if (port)
            {
                Stream &stream = *port.stream;
                for (c = firstGnssByte(stream, awaitSentenceStart);
                     c >= 0; c = stream.available() ? stream.read() : -1)
                {
                    encodeGnssByte((char)c, receivedUtc);
                    // Only build/forward NMEA lines while somebody is
                    // watching the GNSS terminal. The old webServiceBegin
                    // gate kept the terminal empty whenever the web service
                    // had not been started yet.
                    if (fw::web::someoneWatches(fw::web::Live::Nmea))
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
                                    fw::web::showLive(fw::web::Live::Nmea, nmea, nmea_idx);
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
                        ip.fromString(peer.host);
                        gnssClient.connect(ip, peer.port, 5000);
                        log_d("GNSS TCP ReConnect to %s:%d", peer.host, peer.port);
                        delay(5000);
                    }
                    else
                    {
                        // Do not let a continuously readable stream hide a settings change.
                        for (c = firstGnssByte(gnssClient, awaitSentenceStart);
                             c >= 0; c = fw::settings::generation() == peer.generation && gnssClient.available()
                                            ? gnssClient.read() : -1)
                        {
                            encodeGnssByte(c, receivedUtc);
                            if (fw::web::someoneWatches(fw::web::Live::Nmea))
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
                                            fw::web::showLive(fw::web::Live::Nmea, nmea, nmea_idx);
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

            blinkOnFix();

            // Reception diagnostics, so "no fix" problems can be told apart:
            // no bytes at all = wiring/baud/UART disabled, bytes but checksum
            // errors = wrong baud or noise, good checksums but no fix = antenna
            // or sky view.
            if (gnssStatusTimer.due(millis()))
            {
                gnssStatusTimer.restart(millis(), 30000);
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

            // Keep clock and RTC I/O out of the byte loop. Ignore a fix held
            // for more than a second while draining a long burst.
            if (receivedUtc.Month && gps.date.age() <= 1000 && gnssTimeTimer.due(millis()))
            {
                gnssTimeTimer.restart(millis(), 10000);
                if (fw::gnss::syncClock(receivedUtc))
                    log_d("The clock was set by the GNSS receiver");
            }
        }

        // Age the published fix even when no sentence arrives: a silent
        // receiver, a disabled channel or a lost TCP stream.
        fw::gnss::refreshPositionAge(gps);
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
    log_d("GNSS source %s RX=%d TX=%d %lu bps",
          gnssPortName(channel), uart.rx, uart.tx, static_cast<unsigned long>(port.effectiveBaud));
}

// FreeRTOS writes the handle before the new task can run. Until the reader
// completes startup the output of a failed create must never reach diagnostics.
// A running GNSS reader is never deleted, even when its source is disabled.
decltype(taskGPSHandle) gnssTaskHandle()
{
    portENTER_CRITICAL(&taskStartMux);
    const auto handle = taskStarting ? nullptr : taskGPSHandle;
    portEXIT_CRITICAL(&taskStartMux);
    return handle;
}

static bool startGnssReader(bool prepareExisting)
{
    portENTER_CRITICAL(&taskStartMux);
    if (taskStarting)
    {
        if (prepareExisting)
            startupPrepareRequested = true;
        portEXIT_CRITICAL(&taskStartMux);
        return false;
    }
    const bool start = taskGPSHandle == NULL;
    if (start)
        taskStarting = true;
    portEXIT_CRITICAL(&taskStartMux);

    // A channel change can require preparation even with an existing reader.
    if (start || prepareExisting)
        gnssPrepareUart();
    if (!start)
        return true;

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
    return result == pdPASS;
}

void gnssStartTask()
{
    startGnssReader(true);
}

bool gnssEnsureTask()
{
    return startGnssReader(false);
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
