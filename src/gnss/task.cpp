#include "gnss/task.h"

#include "app/tasks.h"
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

char nmea[200];
int nmea_idx = 0;
// NMEA lines pushed to the GNSS terminal (diagnostics)
unsigned long gnssNmeaSent = 0;
// Effective GNSS serial settings, filled in by gnssPrepareUart() and shown in
// the reception diagnostics.
int8_t gnssRxPin = -1;
unsigned long gnssBaudRate = 9600;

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

void taskGPS(void *pvParameters)
{
    int c;
    static unsigned long gnssStatusInterval = 0;
    log_d("GNSS Init");
#ifdef STRIP_PIN
    log_d("GNSS position LED: blue 100 ms on GPIO %d", STRIP_PIN);
#endif
    nmea_idx = 0;

    if (config.gnss_enable)
    {
        if ((config.gnss_channel > 0) && (config.gnss_channel < 4))
        {
            // Only a real AT command may be sent to the module; the previous
            // strstr("AT", command) had the arguments swapped, so every proper
            // command was silently ignored.
            if (strncmp(config.gnss_at_command, "AT", 2) == 0)
            {
                log_d("GNSS send AT command to %s: %s", GNSS_PORT[config.gnss_channel], config.gnss_at_command);
                if (config.gnss_channel == 1)
                {
                    Serial0.println(config.gnss_at_command);
                }
                else if (config.gnss_channel == 2)
                {
                    Serial1.println(config.gnss_at_command);
                }
#if SOC_UART_NUM > 2
                else if (config.gnss_channel == 3)
                {
                    Serial2.println(config.gnss_at_command);
                }
#endif
            }
        }
    }
    for (;;)
    {
        timerGPS = micros() - timerGPS_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerGPS_old = micros();

        if (config.gnss_enable)
        {
            if ((config.gnss_channel > 0) && (config.gnss_channel < 4))
            {
                do
                {
                    c = -1;
                    if (config.gnss_channel == 1)
                    {
                        if (Serial0.available())
                            c = Serial0.read();
                    }
                    else if (config.gnss_channel == 2)
                    {
                        if (Serial1.available())
                            c = Serial1.read();
                    }
#if SOC_UART_NUM > 2
                    else if (config.gnss_channel == 3)
                    {
                        if (Serial2.available())
                            c = Serial2.read();
                    }
#endif
                    if (c > -1)
                    {
                        gps.encode((char)c);
                        // Only build/forward NMEA lines while somebody is
                        // watching the GNSS terminal. The old webServiceBegin
                        // gate kept the terminal empty whenever the web service
                        // had not been started yet.
                        if (ws_gnss.enabled() && !ws_gnss.getClients().isEmpty())
                        {
                            if (nmea_idx > sizeof(nmea) - 1)
                            {
                                nmea_idx = 0;
                                memset(nmea, 0, sizeof(nmea));
                                // SerialGNSS->flush();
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
                        //}
                    }
                    else
                    {
                        break;
                    }
                } while (1);
            }
            else if (config.gnss_channel == 4)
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
                        while (gnssClient.available())
                        {
                            c = (char)gnssClient.read();
                            // Serial.print(c);
                            gps.encode(c);
                            if (ws_gnss.enabled() && !ws_gnss.getClients().isEmpty())
                            {
                                if (nmea_idx > sizeof(nmea) - 1)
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
                const char *gnssName = (config.gnss_channel >= 0 && config.gnss_channel < 5) ? GNSS_PORT[config.gnss_channel] : "NONE";
                log_d("GNSS %s ch=%d chars=%lu sentences=%lu fix=%lu bad=%lu sat=%d sent=%lu lat=%.5f lon=%.5f",
                      gnssName, config.gnss_channel, (unsigned long)gps.charsProcessed(),
                      (unsigned long)gps.passedChecksum(), (unsigned long)gps.sentencesWithFix(),
                      (unsigned long)gps.failedChecksum(), (int)gps.satellites.value(),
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

// Makes sure the UART selected as GNSS source is usable. UART1/UART2 are
// started on demand (enabling GNSS should be enough to receive NMEA), while
// UART0 is shared with the console and is only reported.
void gnssPrepareUart()
{
    fw::settings::Edit edit;
    if (!edit)
        return;

    const int8_t channel = config.gnss_channel;
    if (channel < 1 || channel > 3)
        return;

    unsigned long baud = 9600;
    int8_t rx = -1;
    int8_t tx = -1;
    bool uartOn = false;
    HardwareSerial *port = NULL;

    if (channel == 1)
    {
        baud = config.uart0_baudrate;
        rx = config.uart0_rx_gpio;
        tx = config.uart0_tx_gpio;
        uartOn = config.uart0_enable;
        port = &Serial0;
    }
    else if (channel == 2)
    {
        baud = config.uart1_baudrate;
        rx = config.uart1_rx_gpio;
        tx = config.uart1_tx_gpio;
        uartOn = config.uart1_enable;
        port = &Serial1;
    }
#if SOC_UART_NUM > 2
    else
    {
        baud = config.uart2_baudrate;
        rx = config.uart2_rx_gpio;
        tx = config.uart2_tx_gpio;
        uartOn = config.uart2_enable;
        port = &Serial2;
    }
#endif

    if (baud == 0)
        baud = 9600;
    gnssBaudRate = baud;
    gnssRxPin = rx;

    const bool tncConflict = config.ext_tnc_enable && config.ext_tnc_channel == channel;
    const bool modbusConflict = config.modbus_enable && config.modbus_channel == channel;
#ifdef PPPOS
    const bool pppConflict = config.ppp_enable && (config.ppp_serial + 1) == channel;
#endif

    if (port != NULL && !uartOn)
    {
        if (channel == 2)
            config.uart1_enable = true;
        else if (channel == 3)
            config.uart2_enable = true;
    }
    edit.unlock();

    if (port == NULL)
    {
        log_e("GNSS: this chip has no UART for channel %d", channel);
        return;
    }

    // Any other feature on the same UART would consume the NMEA bytes first.
    if (tncConflict)
        log_e("GNSS: %s is also used by the external TNC - move one of them", GNSS_PORT[channel]);
    if (modbusConflict)
        log_e("GNSS: %s is also used by Modbus - move one of them", GNSS_PORT[channel]);
#ifdef PPPOS
    if (pppConflict)
        log_e("GNSS: %s is also used by the PPP modem - no NMEA will arrive", GNSS_PORT[channel]);
#endif

    if (!uartOn)
    {
        if (channel == 1)
        {
            // Starting UART0 here could steal the console, so just report it.
            log_e("GNSS: UART0 is disabled - enable it in UART Modify or no NMEA will arrive");
            return;
        }
        log_d("GNSS: starting %s on demand, %lu bps, RX GPIO %d", GNSS_PORT[channel], baud, rx);
        port->begin(baud, SERIAL_8N1, rx, tx);
    }

    log_d("GNSS source %s (Serial%d) RX=%d TX=%d %lu bps, uart %s",
          GNSS_PORT[channel], channel - 1, rx, tx, baud, uartOn ? "enabled" : "started now");
}

void gnssStartTask()
{
    // Prepare the UART every time, so a channel/baud change from the web UI is
    // picked up even when the task already exists.
    gnssPrepareUart();

    if (taskGPSHandle != NULL)
        return;

    xTaskCreatePinnedToCore(
        taskGPS,        /* Function to implement the task */
        "taskGPS",      /* Name of the task */
        STACK_TASK_GPS, /* Stack size in byte (ESP-IDF) */
        NULL,           /* Task input parameter */
        5,              /* Priority of the task */
        &taskGPSHandle, /* Task handle. */
        0);             /* Core where the task should run */
    log_d("GNSS task started on %s", GNSS_PORT[config.gnss_channel]);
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
    if (config.gnss_enable)
    {
        if ((config.gnss_channel > 0) && (config.gnss_channel < 4))
        {
            if (strstr("AT", config.gnss_at_command) != NULL)
            {
                if (config.gnss_channel == 1)
                {
                    Serial0.println(config.gnss_at_command);
                }
                else if (config.gnss_channel == 2)
                {
                    Serial1.println(config.gnss_at_command);
                }
#if SOC_UART_NUM > 2
                else if (config.gnss_channel == 3)
                {
                    Serial2.println(config.gnss_at_command);
                }
#endif
            }
        }
    }
}
