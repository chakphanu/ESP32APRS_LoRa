/*
 Name:		ESP32APRS LoRa
 Created:	1-Feb-2024
 Author:	HS5TQA/Atten
 Support APRS-IS: host:aprs.dprns.com port:14580
 Support APRS-CB: host:aprs.dprns.com port:24580
 Support IS monitor: http://aprs.dprns.com:14501
*/

#include <Arduino.h>
#include <freertos/queue.h>
#include <esp_task_wdt.h>
#include "main.h"
#include "board/pmu_pins.h"
#include "aprs/packet_type.h"
#include "millis_timer.h"
#include <LibAPRSesp.h>
#include <limits.h>
#include <KISS.h>
#include "webservice.h"
#include <WiFiUdp.h>
#include "ESP32Ping.h"
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClient.h>
#include <NetworkUdp.h>
#include "cppQueue.h"
#include "digirepeater.h"
#include "igate.h"
#include "igate_downlink.h"
#include "message.h"
#include "wireguardif.h"
#include "wireguard.h"
#include "driver/pcnt.h"

#include "driver/adc.h"
#include "esp_adc_cal.h"
#include <TinyGPS++.h>
#include "smartbeacon.h"
#include <pbuf.h>
#include <parse_aprs.h>

#include "wireguard_vpn.h"

#include <WiFiClientSecure.h>

#include <SoftwareSerial.h>

#include <ModbusMaster.h>

#include "handleATCommand.h"

#include "sensor.h"

#ifdef PCF85063
#include "pcf85063.h"
#endif

#ifdef IP5306
#include "ip5306.h"
#endif

#include <rom/spi_flash.h>
#include "FS.h"
#include <LITTLEFS.h>
#ifdef NAWS4
#include <SPI.h>
#include <SD.h>
#endif

#include <time.h>
#include <atomic>
#include "aprs_is_session.h"
#include "igate_identity.h"

#ifdef MQTT
#include <PubSubClient.h>
#endif

NetworkUDP aprsUDP;

#ifdef APRS_LORA_HT
// #include "AiEsp32RotaryEncoder.h"
#define ROTARY_ENCODER_A_PIN 1
#define ROTARY_ENCODER_B_PIN 2
#define ROTARY_ENCODER_BUTTON_PIN 0

// #define ROTARY_ENCODER_STEPS 4
// AiEsp32RotaryEncoder rotaryEncoder = AiEsp32RotaryEncoder(ROTARY_ENCODER_A_PIN, ROTARY_ENCODER_B_PIN, ROTARY_ENCODER_BUTTON_PIN, -1, ROTARY_ENCODER_STEPS);
const int8_t KNOBDIR[] = {
    0, -1, 1, 0,
    1, 0, 0, -1,
    -1, 0, 0, 1,
    0, 1, -1, 0};

volatile int8_t _oldState;

volatile long _position;        // Internal position (4 times _positionExt)
volatile long _positionExt;     // External position
volatile long _positionExtPrev; // External position (used only for direction checking)

portMUX_TYPE muxKey = portMUX_INITIALIZER_UNLOCKED;
unsigned long keyPeriadTime;
int encoder0Pos = 0;
int encoder0PosPrev = 0;
int posNow = 0;
void IRAM_ATTR doEncoder()
{
    portENTER_CRITICAL_ISR(&muxKey);
    int sig1 = digitalRead(ROTARY_ENCODER_A_PIN);
    int sig2 = digitalRead(ROTARY_ENCODER_B_PIN);
    int8_t thisState = sig1 | (sig2 << 1);

    if (_oldState != thisState)
    {
        _position += KNOBDIR[thisState | (_oldState << 2)];
        _oldState = thisState;
        // Serial.printf("Key:%d\n", _position >> 2);
        _positionExt = _position >> 2;
        if (_positionExtPrev != _positionExt)
        {
            if (_positionExtPrev > _positionExt)
            {
                encoder0Pos--;
            }
            else if (_positionExtPrev < _positionExt)
            {
                encoder0Pos++;
            }
            _positionExtPrev = _positionExt;
            // Serial.printf("Key:%d\n", _positionExt);
        }
    }
    portEXIT_CRITICAL_ISR(&muxKey);
}
#endif

#ifdef PPPOS
#include <PPP.h>
#define PPP_MODEM_APN "internet"
#define PPP_MODEM_PIN "0000" // or NULL
#endif
// WaveShare SIM7600 HW Flow Control
// #define PPP_MODEM_RST       25
// #define PPP_MODEM_RST_LOW   false  //active HIGH
// #define PPP_MODEM_RST_DELAY 200
// #define PPP_MODEM_TX        21
// #define PPP_MODEM_RX        22
// #define PPP_MODEM_RTS       26
// #define PPP_MODEM_CTS       27
// #define PPP_MODEM_FC        ESP_MODEM_FLOW_CONTROL_HW
// #define PPP_MODEM_MODEL     PPP_MODEM_SIM7600


#ifdef NAWS4
#define PPP_MODEM_RST_DELAY 500
#define PPP_MODEM_RST 39
#define PPP_MODEM_RST_LOW true // active LOW
#define PPP_MODEM_TX 41
#define PPP_MODEM_RX 42
#define PPP_MODEM_RTS -1
#define PPP_MODEM_CTS -1
#define PPP_MODEM_FC ESP_MODEM_FLOW_CONTROL_NONE
#define PPP_MODEM_MODEL PPP_MODEM_SIM7000

#define SD_CS 18
// #define SD_MOSI 10
// #define SD_MISO 15
// #define SD_SCK 11
#define SD_SW 48
#else
#ifdef PPPOS
// SIM800 basic module with just TX,RX and RST
#define PPP_MODEM_RST_DELAY 500
#define PPP_MODEM_RST 13
#define PPP_MODEM_RST_LOW true // active LOW
#define PPP_MODEM_TX 12
#define PPP_MODEM_RX 11
#define PPP_MODEM_RTS -1
#define PPP_MODEM_CTS -1
#define PPP_MODEM_FC ESP_MODEM_FLOW_CONTROL_NONE
#define PPP_MODEM_MODEL PPP_MODEM_SIM800
#endif

#endif

// #if !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C6)

#ifdef T_BEAM_S3_SUPREME
#include <XPowersLib.h>
XPowersAXP2101 PMU;
#elif defined(T_BEAM_S3_BPF)
#include <XPowersLib.h>
XPowersAXP2101 PMU;
#endif

#ifdef NAWS4
#include <XPowersLib.h>
XPowersAXP152 PMU;
#endif

#ifdef TTGO_T_Beam_V1_2
#include <XPowersLib.h>
XPowersAXP2101 PMU;
#endif

// #define EEPROM_SIZE 4096

#ifdef APRS_LORA_DONGLE
#define PIXELS_PIN 45
#elif BV5DJ_BOARD
#define PIXELS_PIN 12
#endif

#ifdef HELTEC_V3_GPS
#define LED_TX 35
#elif defined(TTGO_LORA32_V21)
#define LED_TX 25
#elif defined(HELTEC_HTIT_TRACKER)
#define LED_TX 18
#elif defined(TTGO_LORA32_V21)
#define LED_TX 25
#elif defined(HELTEC_HTIT_TRACKER)
#define LED_TX 18
#else
#define LED_TX -1
#endif

#if defined(HELTEC_HTIT_TRACKER)
#define LED_RX 18
#else
#define LED_RX -1
#endif

#ifdef STRIP_PIN
#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel strip = Adafruit_NeoPixel(1, STRIP_PIN, NEO_GRB + NEO_KHZ800);
// portMUX_TYPE ledMux = portMUX_INITIALIZER_UNLOCKED;
void IRAM_ATTR LED_Status(uint8_t r, uint8_t g, uint8_t b)
{
    // portENTER_CRITICAL_ISR(&ledMux);          // ISR start
    strip.setPixelColor(0, strip.Color(r, g, b));
    strip.show();
    // portEXIT_CRITICAL_ISR(&ledMux);
}
#elif defined(APRS_LORA_DONGLE)
#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel strip = Adafruit_NeoPixel(1, PIXELS_PIN, NEO_GRB + NEO_KHZ800);
// portMUX_TYPE ledMux = portMUX_INITIALIZER_UNLOCKED;
void IRAM_ATTR LED_Status(uint8_t r, uint8_t g, uint8_t b)
{
    // portENTER_CRITICAL_ISR(&ledMux);          // ISR start
    strip.setPixelColor(0, strip.Color(r, g, b));
    strip.show();
    // portEXIT_CRITICAL_ISR(&ledMux);
}
#elif defined(BV5DJ_BOARD)
#include <Adafruit_NeoPixel.h>
Adafruit_NeoPixel strip = Adafruit_NeoPixel(2, PIXELS_PIN, NEO_GRB + NEO_KHZ800);

// portMUX_TYPE ledMux = portMUX_INITIALIZER_UNLOCKED;
void LED_Status(uint8_t r, uint8_t g, uint8_t b)
{
    // portENTER_CRITICAL_ISR(&ledMux);          // ISR start
    strip.setPixelColor(0, strip.Color(r, g, b));
    strip.show();
    // portEXIT_CRITICAL_ISR(&ledMux);
}
#else
void LED_Status(uint8_t r, uint8_t g, uint8_t b)
{
    // portENTER_CRITICAL_ISR(&ledMux);          // ISR start
    if (LED_TX > -1)
    {
        if (r > 0)
            digitalWrite(LED_TX, HIGH);
        else
            digitalWrite(LED_TX, LOW);
    }
    if (LED_RX > -1)
    {
        if (g > 0)
            digitalWrite(LED_RX, HIGH);
        else
            digitalWrite(LED_RX, LOW);
    }
    // portEXIT_CRITICAL_ISR(&ledMux);
}
#endif

SemaphoreHandle_t i2c0_mutex = NULL;
SemaphoreHandle_t i2c1_mutex = NULL;
#include <Wire.h>

#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSerifItalic9pt7b.h>
#include "Font/Seven_Segment24pt7b.h"

#ifdef OLED
#include <Adafruit_GFX.h>
#include <Adafruit_I2CDevice.h>

#if defined(SSD1306_72x40)
#define SCREEN_WIDTH 72  // OLED display width, in pixels
#define SCREEN_HEIGHT 40 // OLED display height, in pixels
#else
#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels
#endif

// Declaration for an SSD1306 display connected to I2C (SDA, SCL pins)
#ifdef SH1106
#include <Adafruit_SH1106.h>
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C ///< See datasheet for Address; 0x3D for 128x64, 0x3C for 128x32
Adafruit_SH1106 display(OLED_RESET);
#else
#include <Adafruit_SSD1306.h>
#if defined(TTGO_LORA32_V1)
#define OLED_RESET 16 // Reset pin # (or -1 if sharing Arduino reset pin)
#elif defined(HELTEC_V3_GPS)
#define OLED_RESET 21
#else
#define OLED_RESET -1
#endif
#ifdef SSD1306_72x40
#define SSD1306_NO_SPLASH
#define SCREEN_ADDRESS 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
#else
#define SCREEN_ADDRESS 0x3C //(0x3C for 32-pixel-tall displays, 0x3D for all others).
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
#endif

#endif

#endif

#if defined(ST7735_160x80) || defined(NV3022B3)
#include <Adafruit_GFX_Buffer.h>
#include <Adafruit_GFX.h>    // Core graphics library
#include <Adafruit_ST7735.h> // Hardware-specific library for ST7735
#include "Adafruit_miniTFTWing.h"

#define SCREEN_WIDTH 160
#define SCREEN_HEIGHT 80

// SPIClass hspi;
Adafruit_miniTFTWing ss;

#define BLACK ST77XX_BLACK
#define WHITE ST77XX_WHITE

/* Heltec Wireless Tracker V1.1 */

//
// TFT data from HT_st7735.h
//
#define ST7735_CS_Pin 38
#define ST7735_REST_Pin 39
#define ST7735_DC_Pin 40
#define ST7735_SCLK_Pin 41
#define ST7735_MOSI_Pin 42
#define ST7735_VTFT_CTRL_Pin 3
#define ST7735_WIDTH SCREEN_WIDTH
#define ST7735_HEIGHT SCREEN_HEIGHT
#ifdef NV3022B3
#define ST7735_MODEL INITR_MINI160x80
#else
// mini 160x80, rotate left (INITR_MINI160x80_PLUGIN)
#define ST7735_MODEL INITR_MINI160x80_PLUGIN
#endif

SPIClass TFT_SPI(HSPI);
typedef Adafruit_ST7735 display_t;
typedef Adafruit_GFX_Buffer<display_t> GFXBuffer_t;
GFXBuffer_t display = GFXBuffer_t(SCREEN_HEIGHT, SCREEN_WIDTH, display_t(&TFT_SPI, ST7735_CS_Pin, ST7735_DC_Pin, ST7735_REST_Pin));

#endif

#define FORMAT_LITTLEFS_IF_FAILED true
extern fs::LITTLEFSFS LITTLEFS;

struct pbuf_t aprs;
ParseAPRS aprsParse;

// taskNetwork owns the handshake and input. Web changes only request a
// reset. Serialize complete output lines with disconnect and reconnect.
class AprsIsLink
{
    using Event = AprsIsSession::Event;
    WiFiClient socket;
    AprsIsSession session;
    std::atomic<Event> active{Event::None};
    std::atomic<bool> stopRequested{false};
    uint16_t port = 0;
    char host[sizeof(config.igate_host)] = {};
    char filter[sizeof(config.igate_filter)] = {};
    StaticSemaphore_t storage;
    const SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&storage);

    void close()
    {
        active = Event::None;
        socket.stop();
        session.failed(millis());
    }

    Event service()
    {
        if (stopRequested || !config.igate_en)
        {
            active = Event::None;
            stopRequested = false;
            if (!session.offline())
                close();
            return Event::None;
        }

        char call[10] = {};
        const bool valid = formatIgateCall(call, config.igate_mycall, config.igate_ssid);
        if (session.offline())
        {
            if (session.canConnect(millis()))
            {
                port = config.aprs_port;
                memcpy(host, config.igate_host, sizeof(host));
                memcpy(filter, config.igate_filter, sizeof(filter));
                if (!valid || !memchr(host, 0, sizeof(host)) || !memchr(filter, 0, sizeof(filter)) ||
                    !socket.connect(host, port, 3000))
                {
                    close();
                    return Event::None;
                }
                socket.setNoDelay(true);
                session.connected(millis(), call);
            }
            return Event::None;
        }
        // AT commands can also change login settings without a web reset.
        if (!valid || !session.matches(call) || port != config.aprs_port ||
            strncmp(host, config.igate_host, sizeof(host)) ||
            strncmp(filter, config.igate_filter, sizeof(filter)) ||
            !socket.connected() || session.timedOut(millis()))
        {
            close();
            return Event::None;
        }

        const uint32_t now = millis();
        // At most one wire line per tick. Never block waiting for a newline.
        int available = socket.available();
        for (int i = 0; i < available && i < 512; ++i)
        {
            const int c = socket.read();
            if (c < 0)
                break;
            const Event event = session.feed((char)c, now);
            if (event == Event::None)
                continue;
            if (event == Event::Login)
            {
                char login[128];
                const size_t length = session.login(login, aprsParse.passCode(config.igate_mycall),
                                                    VERSION VERSION_BUILD, filter);
                if (stopRequested || !length || socket.write((const uint8_t *)login, length) != length)
                    close();
            }
            else if (event == Event::Verified || event == Event::ReadOnly)
            {
                active = event;
            }
            return event;
        }
        return Event::None;
    }

public:
    void stop() { stopRequested = true; }

    // Mode B must never delete a task while it owns the client mutex.
    // Defer sleep to the next check if a socket operation is still running.
    bool stopNetworkTask(TaskHandle_t &task)
    {
        stop();
        if (xSemaphoreTake(mutex, 0) != pdTRUE)
            return false;
        if (task)
        {
            vTaskDelete(task);
            task = nullptr;
        }
        close();
        xSemaphoreGive(mutex);
        return true;
    }

    // Existing queue producers use connected() to decide if they can uplink.
    bool connected() const
    {
        return config.igate_en && !stopRequested && active == Event::Verified;
    }

    bool receiving() const
    {
        return config.igate_en && !stopRequested && active != Event::None;
    }

    Event poll(char (&raw)[300])
    {
        if (xSemaphoreTake(mutex, 0) != pdTRUE)
            return Event::None;
        Event event = service();
        if (event == Event::Packet)
        {
            const size_t len = strlen(session.data());
            // Do not feed a clipped line or a suffix into the TNC2 parser.
            if (len < sizeof(raw))
                memcpy(raw, session.data(), len + 1);
            else
                event = Event::None;
        }
        xSemaphoreGive(mutex);
        return event;
    }

    bool writeLine(const char *data, size_t len)
    {
        if (!len || len > 510 || memchr(data, '\r', len) || memchr(data, '\n', len) ||
            !connected() || xSemaphoreTake(mutex, pdMS_TO_TICKS(50)) != pdTRUE)
            return false;
        bool sent = false;
        if (connected() && socket.connected())
        {
            sent = socket.write((const uint8_t *)data, len) == len &&
                   socket.write((const uint8_t *)"\r\n", 2) == 2;
            if (!sent)
                stop();
        }
        xSemaphoreGive(mutex);
        return sent;
    }

    bool writeLine(const char *text) { return writeLine(text, strlen(text)); }
};

static AprsIsLink aprsClient;

bool aprsFeedActive() { return aprsClient.receiving(); }
bool aprsUplinkActive() { return aprsClient.connected(); }
void aprsDisconnect() { aprsClient.stop(); }

TinyGPSPlus gps;

// instantiate ModbusMaster object
ModbusMaster modbus;

#ifndef BV5DJ_BOARD
#define VBAT_PIN 35
#else
#define VBAT_PIN 36
#endif

#define PPP_APN "internet"
#define PPP_USER ""
#define PPP_PASS ""

#ifndef BOOT_PIN
#ifdef __XTENSA__
#define BOOT_PIN 0
#else
#define BOOT_PIN 9
#endif
#endif

#ifdef BV5DJ_BOARD
#define BUTTON_LEFT 27
#define BUTTON_RIGHT 32
#define BUTTON_UP 34
#define BUTTON_DOWN 35
#define KEEP_ALIVE 25 // Trigger -pad in PCB
#define SD_CS 13      // MicroSD card SlaveSelect
#define GPS_PPS 26    // GPS PPS pin
#endif

const char *str_status[] = {
    "IDLE_STATUS",
    "NO_SSID_AVAIL",
    "SCAN_COMPLETED",
    "CONNECTED",
    "CONNECT_FAILED",
    "CONNECTION_LOST",
    "DISCONNECTED"};

WiFiMulti wifiMulti;

time_t systemUptime = 0;
time_t wifiUptime = 0;

uint8_t Sleep_Activate = 0;
unsigned long StandByTick = 0;

bool lastHeard_Flag = 0;
unsigned long lastHeardTimeout = 0;

RTC_DATA_ATTR bool gps_mode;
RTC_DATA_ATTR bool pwr_status = 0;

boolean KISS = false;
bool aprsUpdate = false;

long timeSleep = 0;

boolean gotPacket = false;
AX25Msg incomingPacket;

bool lastPkg = false;
bool afskSync = false;
String lastPkgRaw = "";
float rssi = 0;
float snr = 0;
float freqErr = 0;
uint8_t rfch = 1;

long timeNetwork, timeAprs, timeGui;

long autoResetTimeout = 0;

static QueueHandle_t rxQueue = nullptr;
#if defined OLED || defined ST7735_160x80
struct DisplayPacket
{
    char text[300];
};

static QueueHandle_t dispBuffer = nullptr;

// RF and APRS-IS can run on different cores. Queue an owned, terminated copy
// and drop the newest popup without blocking either producer when full.
static void pushRxDisp(const char *line, size_t length)
{
    if (!dispBuffer)
        return;

    DisplayPacket packet = {};
    if (length >= sizeof(packet.text))
        length = sizeof(packet.text) - 1;
    memcpy(packet.text, line, length);
    if (xQueueSend(dispBuffer, &packet, 0) != pdPASS)
        log_v("RX display queue full");
}

cppQueue queTxDisp(sizeof(txDisp), 5, IMPLEMENTATION); // Instantiate queue

void pushTxDisp(uint8_t ch, const char *name, char *info)
{
    if (!config.tx_display)
        return;

    size_t name_len = strlen(name);
    size_t info_len = strlen(info);
    if ((name_len > 1 && name_len < 12) && (info_len > 1 && info_len < 50))
    {
        txDisp pkg;
        pkg.tx_ch = ch;
        memset(pkg.name, 0, 12);
        memset(pkg.info, 0, 50);
        strncpy(pkg.name, name, name_len);
        strncpy(pkg.info, info, info_len);
        queTxDisp.push(&pkg); // ใส่แพ็จเก็จจาก TNC ลงคิวบัพเฟอร์
    }
}
#endif

statusType status;
// RTC_DATA_ATTR igateTLMType igateTLM;
RTC_DATA_ATTR dataTLMType systemTLM;
txQueueType *txQueue;
static StaticSemaphore_t txQueueLock;
static const SemaphoreHandle_t txQueueMutex = xSemaphoreCreateMutexStatic(&txQueueLock);
RTC_DATA_ATTR double LastLat, LastLng;
RTC_DATA_ATTR time_t lastTimeStamp;
RTC_DATA_ATTR uint32_t COUNTER0_RAW;
RTC_DATA_ATTR uint32_t COUNTER1_RAW;

extern msgType *msgQueue;

extern RTC_DATA_ATTR uint8_t digiCount;

String RF_VERSION;

Configuration config;

RTC_DATA_ATTR pkgListType *pkgList;

RTC_DATA_ATTR TelemetryType *Telemetry;

RTC_DATA_ATTR float VBat;
RTC_DATA_ATTR bool VBat_Flag = false;
RTC_DATA_ATTR float TempNTC;
bool VbatRead = true;

#ifdef SDCARD
bool sdCardMounted = false;
bool lastState = true; // สถานะเริ่มต้นจากขา SD_SW
// ตรวจสอบสวิตช์ตรวจจับ SD Card (SD_SW active LOW: 0=เสียบ, 1=ถอด)
// mount/unmount SD Card อัตโนมัติ
void checkSDCard()
{
    //static bool lastState = digitalRead(SD_SW); // สถานะเริ่มต้นจากขา
    bool current = (bool)digitalRead(SD_SW);
    if (current == lastState)
        return;
    
    if (current == LOW && lastState == HIGH) // Active 0 = มี SD Card เสียบ
    {
        log_d("SD Card Switch Detect LOW");
        if (!sdCardMounted)
        {
            log_d("SD Card insert detected, mounting...");    
            while(digitalRead(config.rf_nss_gpio) == LOW || digitalRead(config.rf1_nss_gpio) == LOW) // รอให้ขา NSS เป็น HIGH ก่อน
            {
                log_d("Waiting for SPI NSS pin to be HIGH...");
                delay(100);
            }
            SPI.begin(config.rf_sclk_gpio, config.rf_miso_gpio, config.rf_mosi_gpio);
            if (SD.begin(SD_CS, SPI, 4000000) && (SD.cardType() != CARD_NONE))
            {
                sdCardMounted = true;
                log_d("SD Card inserted, mounted. Size: %llu MB", SD.cardSize() / (1024 * 1024));
            }
            else
            {
                SD.end();
                log_d("SD Card insert detected but mount failed");
            }
        }
    }
    else if (current == HIGH && lastState == LOW)  // Active 1 = SD Card ถูกถอดออก
    {
        log_d("SD Card Switch Detect HIGH");
        if (sdCardMounted)
        {
            log_d("SD Card remove detected, unmounting...");
            while(digitalRead(config.rf_nss_gpio) == LOW || digitalRead(config.rf1_nss_gpio) == LOW) // รอให้ขา NSS เป็น HIGH ก่อน
            {
                log_d("Waiting for SPI NSS pin to be HIGH...");
                delay(100);
            }
            SD.end();
            sdCardMounted = false;
            log_d("SD Card removed, unmounted");
        }
    }
    lastState = current;
}
#endif

RTC_NOINIT_ATTR uint16_t TLM_SEQ;
RTC_NOINIT_ATTR uint16_t IGATE_TLM_SEQ;
RTC_NOINIT_ATTR uint16_t DIGI_TLM_SEQ;

TaskHandle_t taskNetworkHandle;
TaskHandle_t taskAPRSHandle;
TaskHandle_t taskAPRSPollHandle;
TaskHandle_t taskSerialHandle;
TaskHandle_t taskGPSHandle;
TaskHandle_t taskSensorHandle = nullptr;

// Boot and Mode B wake use the same stack, priority and core.
static void startSensorTask()
{
    if (taskSensorHandle)
        return;
#ifdef __XTENSA__
    constexpr int priority = 1, core = 1;
#else
    constexpr int priority = 4, core = 0;
#endif
    if (xTaskCreatePinnedToCore(taskSensor, "taskSensor", STACK_TASK_SENSOR, nullptr,
                                priority, &taskSensorHandle, core) != pdPASS)
    {
        taskSensorHandle = nullptr;
        log_e("Failed to create sensor task");
    }
}

static void stopSensorTask()
{
    if (taskSensorHandle)
    {
        vTaskDelete(taskSensorHandle);
        taskSensorHandle = nullptr;
    }
}

unsigned long timerNetwork, timerNetwork_old;
unsigned long timerAPRS, timerAPRS_old;
unsigned long timerGPS, timerGPS_old;
unsigned long timerSerial, timerSerial_old;

unsigned long timeLEDoff = 500, timeLEDon = 10;

bool firstGpsTime = true;
time_t startTime = 0;

#ifdef BLUETOOTH
#if !defined(CONFIG_IDF_TARGET_ESP32)
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
#else
#include "BluetoothSerial.h"
BluetoothSerial SerialBT;
#endif
#endif // !defined(CONFIG_IDF_TARGET_ESP32)

int pkgTNC_count = 0;

xQueueHandle pcnt_evt_queue;              // A queue to handle pulse counter events
pcnt_isr_handle_t user_isr_handle = NULL; // user's ISR service handle

/* A sample structure to pass events from the PCNT
 * interrupt handler to the main program.
 */
typedef struct
{
    int unit;                // the PCNT unit that originated an interrupt
    uint32_t status;         // information on the event type that caused the interrupt
    unsigned long timeStamp; // The time the event occured
} pcnt_evt_t;

unsigned long upTimeStamp = 0;
void convertSecondsToDHMS(char *dmhs, unsigned long totalSeconds)
{
    // Calculate days, hours, minutes, and seconds
    unsigned int days = totalSeconds / 86400;           // 86400 seconds in a day
    unsigned int hours = (totalSeconds % 86400) / 3600; // 3600 seconds in an hour
    unsigned int minutes = (totalSeconds % 3600) / 60;  // 60 seconds in a minute
    unsigned int seconds = totalSeconds % 60;

    sprintf(dmhs, "%dD[%d:%d:%d]", days, hours, minutes, seconds);
}

// #include "esp_heap_monitor.h"

void checkHeap()
{
    log_d("Free Heap: %d", heap_caps_get_free_size(MALLOC_CAP_8BIT));
    log_d("Min Free Heap: %d", heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
}

#include "board/power.inc"

char EVENT_TX_POSITION = 0;
unsigned char SB_SPEED = 0, SB_SPEED_OLD = 0;
int16_t SB_HEADING = 0;
uint16_t tx_interval = 0, igate_tx_interval, digi_tx_interval; // How often we transmit, in seconds
unsigned int tx_counter, igate_tx_counter, digi_tx_counter;    // Incremented every second
int16_t last_heading = 0;                                     // Reference course in degrees
uint16_t trk_interval = 15;

void smartbeacon(void)
{
    // Adaptive beacon rate
    if (SB_SPEED >= config.trk_hspeed)
    {
        tx_interval = (uint16_t)config.trk_maxinterval;
    }
    else
    {
        if (SB_SPEED <= config.trk_lspeed)
        {
            // Speed is below lower limit - use minimum rate
            tx_interval = (uint16_t)config.trk_slowinterval;
        }
        else
        {
            // In between, do SmartBeaconing calculations
            if (SB_SPEED <= 0)
                SB_SPEED = 1;
            tx_interval = (trk_interval * config.trk_hspeed) / SB_SPEED;
            if (tx_interval < 5)
                tx_interval = 5;
            if (tx_interval > config.trk_maxinterval)
                tx_interval = (uint16_t)config.trk_maxinterval;

            // Corner pegging uses the course recorded at the last beacon.
            if (headingChangeDegrees(last_heading, SB_HEADING) > config.trk_minangle)
            {
                if ((tx_counter > config.trk_mininterval) && (SB_SPEED > 1))
                {
                    EVENT_TX_POSITION = 3;
                }
                else
                {
                    tx_interval = config.trk_mininterval;
                }
            }
        }
    }
}

// (2^31 / 180) / 380926 semicircles per Base 91 unit
static unsigned long b91val[4] = {23601572L, 259358L, 2851L, 32L};
// Constants for converting lat/lon to semicircles
static long valtable[] = {1193046471L, 119304647L, 11930465L, 1988411L, 198841L, 19884L, 1988L, 199L, 20L, 2L};

// Takes degrees and fractional minutes and returns 2^31/180 degrees
// West and South values are negative
long semicircles(char *degstr, char hemi)
{
    char dgt = 0, *p;
    long ltemp = 0;
    if (degstr[4] == '.')
        dgt++; // Skip hundreds place if we know we're doing latitude
    p = degstr;
    for (; dgt < 10; p++)
    {
        if (*p == '.')
            continue;
        if (!isdigit(*p))
            break;
        ltemp += (*p & 0x0f) * valtable[dgt];
        dgt++;
    }
    if (hemi)
        return -ltemp;
    return ltemp;
}

// Converts semicircles to Base 91 units (must be properly biased first)
// Non-reentrant use of ltemp, but we only call this function in one place
void base91encode(long ltemp, char *s)
{
    // (2^31 / 180) / 380926 semicircles per Base 91 unit
    unsigned char c;

    for (c = 0; c < 4; c++)
    {
        s[c] = '!';
        while (ltemp >= b91val[c])
        {
            // reset_watchdog;
            ltemp -= b91val[c];
            s[c]++;
        }
    }
}

void telemetry_base91(char *cdata, char *output, size_t outputsize)
{
    int x, d1, d2;
    int i = 0;
    // Returns first token
    char *token = strtok(cdata, ",");
    output[i++] = '|';
    // Keep printing tokens while one of the
    // delimiters present in str[].
    while (token != NULL)
    {
        // printf(" % s\n", token);
        x = atoi(token);
        if (x > 8280)
            x = 8280;
        if (x < 0)
            x = 0;
        d1 = int(x / 91);
        d2 = x % 91;
        output[i++] = d1 + 33;
        output[i++] = d2 + 33;
        token = strtok(NULL, ",");
    }
    output[i++] = '|';
    outputsize = i;
}

/// Degrees to radians.
#define DEG2RAD(x) (x / 360 * 2 * PI)
/// Radians to degrees.
#define RAD2DEG(x) (x * (180 / PI))

// double direction(double lon0, double lat0, double lon1, double lat1)
// {
//     double direction;

//     /* Convert degrees into radians. */
//     lon0 = DEG2RAD(lon0);
//     lat0 = DEG2RAD(lat0);
//     lon1 = DEG2RAD(lon1);
//     lat1 = DEG2RAD(lat1);

//     /* Direction from Aviation Formulary V1.42 by Ed Williams by way of
//      * http://mathforum.org/library/drmath/view/55417.html */
//     direction = atan2(sin(lon1 - lon0) * cos(lat1), cos(lat0) * sin(lat1) - sin(lat0) * cos(lat1) * cos(lon1 - lon0));
//     if (direction < 0)
//     {
//         /* Make direction positive. */
//         direction += 2 * PI;
//     }

//     return RAD2DEG(direction);
// }

// double distance(double lon0, double lat0, double lon1, double lat1)
// {
//     double dlon;
//     double dlat;
//     double a, c;
//     /* Convert degrees into radians. */
//     lon0 = DEG2RAD(lon0);
//     lat0 = DEG2RAD(lat0);
//     lon1 = DEG2RAD(lon1);
//     lat1 = DEG2RAD(lat1);

//     /* Use the haversine formula for distance calculation
//      * http://mathforum.org/library/drmath/view/51879.html */
//     dlon = lon1 - lon0;
//     dlat = lat1 - lat0;
//     a = pow(sin(dlat / 2), 2) + cos(lat0) * cos(lat1) * pow(sin(dlon / 2), 2);
//     c = 2 * atan2(sqrt(a), sqrt(1 - a));

//     return c * 6366.71; /* in kilometers */
// }

String deg2lat(double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'N';
    }
    else
    {
        sign = 'S';
        deg *= -1;
    }

    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    char dmm[10];
    sprintf(dmm, "%02d%02d.%02d%c", id, im, imm, sign);
    return String(dmm);
}

void deg2lat(char *dmm, double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'N';
    }
    else
    {
        sign = 'S';
        deg *= -1;
    }

    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    sprintf(dmm, "%02d%02d.%02d%c", id, im, imm, sign);
}

String deg2lon(double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'E';
    }
    else
    {
        sign = 'W';
        deg *= -1;
    }
    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    char dmm[10];
    sprintf(dmm, "%03d%02d.%02d%c", id, im, imm, sign);
    return String(dmm);
}

void deg2lon(char *dmm, double deg)
{
    char sign;
    if (deg > 0.0F)
    {
        sign = 'E';
    }
    else
    {
        sign = 'W';
        deg *= -1;
    }
    uint id = (uint)floor(deg);
    uint im = (uint)((deg - (double)id) * 60);
    uint imm = (uint)round((((deg - (double)id) * 60) - (double)im) * 100);
    if (imm >= 100) { imm = 0; im++; }
    if (im >= 60)   { im = 0;  id++; }
    sprintf(dmm, "%03d%02d.%02d%c", id, im, imm, sign);
}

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

String getValue(String data, char separator, int index)
{
    int found = 0;
    int strIndex[] = {0, -1};
    int maxIndex = data.length();

    for (int i = 0; i <= maxIndex && found <= index; i++)
    {
        if (data.charAt(i) == separator || i == maxIndex)
        {
            found++;
            strIndex[0] = strIndex[1] + 1;
            strIndex[1] = (i == maxIndex) ? i + 1 : i;
        }
    }
    return found > index ? data.substring(strIndex[0], strIndex[1]) : "";
} // END

boolean isValidNumber(String str)
{
    for (int i = 0; i < str.length(); i++)
    {
        if (isDigit(str.charAt(i)))
            return true;
    }
    return false;
}

uint8_t checkSum(uint8_t *ptr, size_t count)
{
    uint8_t lrc, tmp;
    uint16_t i;
    lrc = 0;
    for (i = 0; i < count; i++)
    {
        tmp = *ptr++;
        lrc = lrc ^ tmp;
    }
    return lrc;
}

#include "storage/packet_log.inc"

// void saveEEPROM()
// {
//     uint8_t chkSum = 0;
//     byte *ptr;
//     ptr = (byte *)&config;
//     EEPROM.writeBytes(1, ptr, sizeof(Configuration));
//     chkSum = checkSum(ptr, sizeof(Configuration));
//     EEPROM.write(0, chkSum);
//     EEPROM.commit();
// #ifdef DEBUG
//     Serial.print("Save EEPROM ChkSUM=");
//     Serial.println(chkSum, HEX);
// #endif
//     saveConfiguration("/default.cfg",config);
// }

static MillisTimer ntpTimer;
unsigned long pingTimeout;

bool psramBusy = false;

const char *lastTitle = "LAST HEARD";

int tlmList_Find(char *call)
{
    int i;
    // Prefer an exact match so "CALL" does not pick up the entry of "CALL-9".
    for (i = 0; i < TLMLISTSIZE; i++)
    {
        if (strcmp(Telemetry[i].callsign, call) == 0)
            return i;
    }
    for (i = 0; i < TLMLISTSIZE; i++)
    {
        if (strstr(Telemetry[i].callsign, call) != NULL)
            return i;
    }
    return -1;
}

int tlmListOld()
{
    int i, ret = 0;
    time_t minimum = Telemetry[0].time;
    for (i = 1; i < TLMLISTSIZE; i++)
    {
        if (Telemetry[i].time < minimum)
        {
            minimum = Telemetry[i].time;
            ret = i;
        }
        if (Telemetry[i].time > now())
            Telemetry[i].time = 0;
    }
    return ret;
}

// Copies an APRS name into a Telemetry[] field, trimming the space padding used
// by object/item names (the destination holds 9 characters plus the terminator).
static void tlmNameCopy(char *dest, size_t destSize, const char *name)
{
    size_t n = strlen(name);
    while (n > 0 && name[n - 1] == ' ')
        n--;
    if (n >= destSize)
        n = destSize - 1;
    memcpy(dest, name, n);
    dest[n] = '\0';
}

// Exact match on the stored telemetry name (callsign or object/item name).
static int tlmList_FindName(const char *name)
{
    char key[10];
    tlmNameCopy(key, sizeof(key), name);
    for (int i = 0; i < TLMLISTSIZE; i++)
    {
        if (strcmp(Telemetry[i].callsign, key) == 0)
            return i;
    }
    return -1;
}

// Keeps the PARM names short enough for the displays (as the OLED page did).
static void tlmCleanParm(char *parm)
{
    if (strstr(parm, "RxTraffic") != NULL)
        strcpy(parm, "RX");
    if (strstr(parm, "TxTraffic") != NULL)
        strcpy(parm, "TX");
    if (strstr(parm, "RxDrop") != NULL)
        strcpy(parm, "DROP");
    parm[6] = '\0';
}

// Units are at most 3 characters and never contain a slash.
static void tlmCleanUnit(char *unit)
{
    unit[3] = '\0';
    for (int i = 0; i < 3; i++)
    {
        if (unit[i] == '/')
            unit[i] = '\0';
    }
}

int tlmListUpdate(struct pbuf_t *aprs, const char *name)
{
    if (aprs == NULL || name == NULL || name[0] == '\0' || Telemetry == NULL)
        return -1;

    const bool hasValue = (aprs->flags & (F_TLM | F_B91TLM)) != 0;
    const bool hasDefine = (aprs->flags & (F_PARM | F_UNIT | F_EQNS | F_BITS)) != 0;
    if (!hasValue && !hasDefine)
        return -1;

    int idx = tlmList_FindName(name);
    if (idx < 0)
    {
        idx = tlmListOld();
        if (idx < 0)
            return -1;
        memset(&Telemetry[idx], 0, sizeof(TelemetryType));
        tlmNameCopy(Telemetry[idx].callsign, sizeof(Telemetry[idx].callsign), name);
    }
    Telemetry[idx].time = now();

    if (aprs->flags & F_UNIT)
    {
        memcpy(Telemetry[idx].UNIT, aprs->tlm_unit.val, sizeof(Telemetry[idx].UNIT));
        for (int i = 0; i < 5; i++)
            tlmCleanUnit(Telemetry[idx].UNIT[i]);
    }
    else if (aprs->flags & F_PARM)
    {
        memcpy(Telemetry[idx].PARM, aprs->tlm_parm.val, sizeof(Telemetry[idx].PARM));
        for (int i = 0; i < 5; i++)
            tlmCleanParm(Telemetry[idx].PARM[i]);
    }
    else if (aprs->flags & F_EQNS)
    {
        for (int i = 0; i < 15; i++)
            Telemetry[idx].EQNS[i] = aprs->tlm_eqns.val[i];
        Telemetry[idx].EQNS_FLAG = true;
    }
    else if (aprs->flags & F_BITS)
    {
        Telemetry[idx].BITS_FLAG = aprs->telemetry.bitsFlag;
    }
    else if (hasValue)
    {
        for (int i = 0; i < 5; i++)
        {
            Telemetry[idx].VAL[i] = aprs->telemetry.val[i];
            Telemetry[idx].RAW[i] = aprs->telemetry.val[i];
        }
        Telemetry[idx].BITS = aprs->telemetry.bits;
        Telemetry[idx].bits_valid = aprs->telemetry.bits_set;
        Telemetry[idx].seq = aprs->telemetry.seq;
        Telemetry[idx].ch_mask = (aprs->flags & F_B91TLM)
                                     ? (uint8_t)((1u << aprs->b91_ch) - 1u)
                                     : 0x1F;
        if (Telemetry[idx].ch_mask == 0)
            Telemetry[idx].ch_mask = 0x01;
    }
    return idx;
}

// Parses a stored TNC2 packet ("src>dst,path:info") with the APRS parser so the
// telemetry values/definitions of the packet can be read.
static bool pkgRawToAprs(const char *raw, struct pbuf_t *aprs, ParseAPRS &aprsParse)
{
    memset(aprs, 0, sizeof(struct pbuf_t));
    size_t len = strlen(raw);
    if (len > sizeof(aprs->data) - 1)
        len = sizeof(aprs->data) - 1;
    aprs->buf_len = sizeof(aprs->data);
    aprs->packet_len = (int)len;
    memcpy(aprs->data, raw, len);
    aprs->data[len] = '\0';

    const char *pos_gt = strchr(aprs->data, '>');
    const char *pos_colon = strchr(aprs->data, ':');
    if (pos_gt == NULL || pos_colon == NULL || pos_colon <= pos_gt)
        return false;

    const int start_dst = (int)(pos_gt - aprs->data);
    const int start_info = (int)(pos_colon - aprs->data);
    if (start_dst <= 0 || start_info <= start_dst + 1)
        return false;

    const char *pos_comma = strchr(aprs->data, ',');
    int end_ssid = (pos_comma != NULL) ? (int)(pos_comma - aprs->data) : start_info;
    if (end_ssid <= start_dst || end_ssid > start_info)
        end_ssid = start_info;

    const char *pos_dash = strchr(aprs->data + start_dst, '-');
    if (pos_dash != NULL && pos_dash > aprs->data + end_ssid)
        pos_dash = NULL;

    aprs->dstcall_end_or_ssid = (pos_dash != NULL) ? pos_dash : &aprs->data[end_ssid];
    aprs->info_start = &aprs->data[start_info + 1];
    aprs->dstname = &aprs->data[start_dst + 1];
    aprs->dstname_len = end_ssid - start_dst;
    aprs->dstcall_end = &aprs->data[end_ssid];
    aprs->srccall_end = &aprs->data[start_dst];
    return aprsParse.parse_aprs(aprs);
}

int pkgList_Find(char *call)
{
    int i;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (strstr(pkgList[(int)i].calsign, call) != NULL)
            return i;
    }
    return -1;
}

int pkgList_Find(char *call, uint16_t type)
{
    int i;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (pkgList[i].type == type)
        {
            if (strstr(pkgList[i].calsign, call) != NULL)
            {
                return i;
            }
        }
    }
    return -1;
}

int pkgList_Find(char *call, char *object, uint16_t type)
{
    int i;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (pkgList[i].type == type)
        {
            if (strnstr(pkgList[i].calsign, call, strlen(call)) != NULL)
            {
                if (strnstr(pkgList[i].object, object, strlen(object)) != NULL)
                    return i;
            }
        }
    }
    return -1;
}

int pkgListOld()
{
    int i, ret = -1;
    time_t minimum = time(NULL) + 86400; // pkgList[0].time;
    for (i = 0; i < PKGLISTSIZE; i++)
    {
        if (pkgList[(int)i].time < minimum)
        {
            minimum = pkgList[(int)i].time;
            ret = i;
        }
    }
    return ret;
}

void sort(pkgListType a[], int size)
{
    pkgListType t;
    char *ptr1;
    char *ptr2;
    char *ptr3;
    ptr1 = (char *)&t;
    // #ifdef BOARD_HAS_PSRAM
    //     while (psramBusy)
    //         delay(1);
    //     psramBusy = true;
    // #endif
    for (int i = 0; i < (size - 1); i++)
    {
        for (int o = 0; o < (size - (i + 1)); o++)
        {
            if (a[o].time < a[o + 1].time)
            {
                ptr2 = (char *)&a[o];
                ptr3 = (char *)&a[o + 1];
                memcpy(ptr1, ptr2, sizeof(pkgListType));
                memcpy(ptr2, ptr3, sizeof(pkgListType));
                memcpy(ptr3, ptr1, sizeof(pkgListType));
            }
        }
    }
    // psramBusy = false;
}

void sortPkgDesc(pkgListType a[], int size)
{
    pkgListType t;
    char *ptr1;
    char *ptr2;
    char *ptr3;
    ptr1 = (char *)&t;
    // #ifdef BOARD_HAS_PSRAM
    //     while (psramBusy)
    //         delay(1);
    //     psramBusy = true;
    // #endif
    for (int i = 0; i < (size - 1); i++)
    {
        for (int o = 0; o < (size - (i + 1)); o++)
        {
            if (a[o].pkg < a[o + 1].pkg)
            {
                ptr2 = (char *)&a[o];
                ptr3 = (char *)&a[o + 1];
                memcpy(ptr1, ptr2, sizeof(pkgListType));
                memcpy(ptr2, ptr3, sizeof(pkgListType));
                memcpy(ptr3, ptr1, sizeof(pkgListType));
            }
        }
    }
    // psramBusy = false;
}

pkgListType getPkgList(int idx)
{
    pkgListType ret;
    // #ifdef BOARD_HAS_PSRAM
    //     while (psramBusy)
    //         delay(1);
    //     psramBusy = true;
    // #endif
    memset(&ret, 0, sizeof(pkgListType));
    if (idx < PKGLISTSIZE)
        memcpy(&ret, &pkgList[idx], sizeof(pkgListType));
    // psramBusy = false;
    return ret;
}

// rf holds the RF info captured with the frame in the receive queue; when NULL
// (INET/external TNC callers) the rssi/snr/freqErr/rfch globals are used.
int pkgListUpdate(char *call, char *raw, uint16_t type, bool channel, const rfRxInfoType *rf = NULL)
{
    size_t len;
    if (*call == 0)
    {
        log_d("call Fail!");
        return -1;
    }
    if (*raw == 0)
    {
        log_d("raw Fail!");
        return -1;
    }

    // int start_info = strchr(':',0);

    char callsign[11];
    char object[11];
    size_t sz = strlen(call);
    memset(callsign, 0, 11);
    if (sz > 10)
        sz = 10;
    // strncpy(callsign, call, sz);
    memcpy(callsign, call, sz);

    // if(APRS_checkValidCallsign(callsign)==false){
    //     log_d("CheckValidCall Fail!");
    //     return -1;
    // }
    if (!isValidToken(callsign, false))
    {
        log_d("CheckValidCall Fail!");
        return -1;
    }

    int i = -1;

    memset(object, 0, sizeof(object));
    if (type & FILTER_ITEM)
    {
        int x = 0;
        char *body = strchr(raw, ':');
        if (body != NULL)
        {
            body += 2;

            for (int z = 0; z < 9 && body[z] != '!' && body[z] != '_'; z++)
            {
                if (body[z] < 0x30 || body[z] > 0x7A)
                {
#if (CORE_DEBUG_LEVEL > 0)
                    log_d("\titem name has unprintable characters");
#endif
                    break; /* non-printable */
                }
                object[x++] = body[z];
            }
            object[x] = 0;
        }
        i = pkgList_Find(callsign, object, type);
    }
    else if (type & FILTER_OBJECT)
    {
        int x = 0;
        char *body = strchr(raw, ':');
        // log_d("body=%s",body);
        if (body != NULL)
        {
            body += 2;
            for (int z = 0; z < 9; z++)
            {
                if (body[z] < 0x30 || body[z] > 0x7A)
                {
#if (CORE_DEBUG_LEVEL > 0)
                    log_d("\tobject name has unprintable characters");
#endif
                    break; // non-printable
                }
                object[x++] = body[z];
                // if (raw[i] != ' ')
                //     namelen = i;
            }
            object[x] = 0;
        }
        i = pkgList_Find(callsign, object, type);
    }
    else
    {
        i = pkgList_Find(callsign, type);
    }

    if (i > PKGLISTSIZE)
    {
        psramBusy = false;
        log_d("pkgListSize>%d", PKGLISTSIZE);
        return -1;
    }
    bool pkgStored = false;
    if (i > -1)
    { // Found call in old pkg
        if ((channel == 1) || (channel == pkgList[i].channel))
        {
            pkgStored = true;
            pkgList[i].time = time(NULL);
            pkgList[i].pkg++;
            pkgList[i].type = type;
            // memcpy(pkgList[i].object,object,sizeof(object));
            if (channel == 0)
            {
                pkgList[i].rssi = rf ? rf->rssi : rssi;
                pkgList[i].snr = rf ? rf->snr : snr;
                pkgList[i].freqErr = rf ? rf->freqErr : freqErr;
                pkgList[i].rfch = rf ? rf->rfch : rfch;
            }
            else
            {
                // Keep rfch current: 0 marks a packet that did not arrive over an
                // internal radio (APRS-IS or an external TNC), so the web UI can
                // report the real reception channel of the stored packet.
                pkgList[i].rfch = 0;
                pkgList[i].rssi = -140;
                pkgList[i].snr = 0;
                pkgList[i].freqErr = 0;
            }
            len = strlen(raw);
            pkgList[i].length = len + 1;
            if (pkgList[i].raw != NULL)
            {
                pkgList[i].raw = (char *)realloc(pkgList[i].raw, pkgList[i].length);
            }
            else
            {
                pkgList[i].raw = (char *)calloc(pkgList[i].length, sizeof(char));
            }
            if (pkgList[i].raw)
            {
                memset(pkgList[i].raw, 0, pkgList[i].length);
                memcpy(pkgList[i].raw, raw, len);
                pkgList[i].raw[len] = 0;
#if (CORE_DEBUG_LEVEL > 0)
                log_d("Update: pkgList_idx=%d callsign:%s object:%s", i, callsign, object);
#endif
            }
        }
    }
    else
    {
        i = pkgListOld(); // Search free in array
        if (i > PKGLISTSIZE || i < 0)
        {
            psramBusy = false;
            log_d("pkgListSize>%d", PKGLISTSIZE);
            return -1;
        }
        // memset(&pkgList[i], 0, sizeof(pkgListType));
        pkgStored = true;
        pkgList[i].channel = channel;
        pkgList[i].time = time(NULL);
        pkgList[i].pkg = 1;
        pkgList[i].type = type;
        if (strlen(object) > 3)
        {
            memcpy(pkgList[i].object, object, 9);
            pkgList[i].object[9] = 0;
        }
        else
        {
            memset(pkgList[i].object, 0, sizeof(pkgList[i].object));
        }
        if (channel == 0)
        {
            pkgList[i].rssi = rf ? rf->rssi : rssi;
            pkgList[i].snr = rf ? rf->snr : snr;
            pkgList[i].freqErr = rf ? rf->freqErr : freqErr;
            pkgList[i].rfch = rf ? rf->rfch : rfch;
        }
        else
        {
            pkgList[i].rssi = -140;
            pkgList[i].snr = 0;
            pkgList[i].freqErr = 0;
            pkgList[i].rfch = 0;
        }
        // strcpy(pkgList[i].calsign, callsign);
        memset(pkgList[i].calsign, 0, sizeof(pkgList[i].calsign));
        memcpy(pkgList[i].calsign, callsign, strlen(callsign));
        len = strlen(raw);
        pkgList[i].length = len + 1;
        if (pkgList[i].raw != NULL)
        {
            pkgList[i].raw = (char *)realloc(pkgList[i].raw, pkgList[i].length);
        }
        else
        {
            pkgList[i].raw = (char *)calloc(pkgList[i].length, sizeof(char));
        }
        if (pkgList[i].raw)
        {
            memset(pkgList[i].raw, 0, pkgList[i].length);
            memcpy(pkgList[i].raw, raw, len);
            pkgList[i].raw[len] = 0;
#if (CORE_DEBUG_LEVEL > 0)
            log_d("New: pkgList_idx=%d callsign:%s object:%s", i, callsign, object);
#endif
        }
    }
    /* Telemetry data (T#...), telemetry definitions (:PARM./:UNIT./:EQNS./:BITS.)
     * and Base-91 telemetry embedded in a comment update the telemetry table.
     * The table index is kept in the packet so the web UI can show the channel
     * names, units and equation-scaled values. */
    if (pkgStored)
    {
        pkgList[i].tlm = -1;
        const char *info = strchr(raw, ':');
        if (info != NULL)
        {
            info++;
            if ((info[0] == 'T' && info[1] == '#') || strchr(info, '|') != NULL ||
                strstr(info, "PARM.") != NULL || strstr(info, "UNIT.") != NULL ||
                strstr(info, "EQNS.") != NULL || strstr(info, "BITS.") != NULL)
            {
                struct pbuf_t *aprs = (struct pbuf_t *)calloc(1, sizeof(struct pbuf_t));
                if (aprs != NULL)
                {
                    ParseAPRS aprsParse;
                    if (pkgRawToAprs(raw, aprs, aprsParse))
                    {
                        int tlm_idx = tlmListUpdate(aprs, (object[0] != '\0') ? object : callsign);
                        if (tlm_idx >= 0)
                            pkgList[i].tlm = (int8_t)tlm_idx;
                    }
                    free(aprs);
                }
            }
        }
    }
    lastHeard_Flag = true;
    lastHeardTimeout = millis() + 1000;
    return i;
}

static DigiHistory digiHistory;

// Called by the poll task before it releases the RF1 transmit slot.
void aprs_tx_callback(bool success)
{
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    digiHistory.finish(success, millis());
    xSemaphoreGive(txQueueMutex);
}

// Only taskAPRS consumes or cancels entries. Replace a waiting copy using
// the updated path, but do not repeat an in-flight or recently sent packet.
static bool suppressDigi(const AX25Msg &packet, const DigiKey &key)
{
    if (!txQueue || !key.length)
        return true;

    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    const bool suppress = digiHistory.suppress(key, millis());
    for (int i = 0; i < PKGTXSIZE; ++i)
    {
        txQueueType &entry = txQueue[i];
        if (entry.Channel != RF_CHANNEL || !entry.digi.matches(key))
            continue;
        // The queued line is still available, so verify all payload bytes too.
        const char *sep = static_cast<const char *>(memchr(entry.Info, ':', entry.length));
        if (!sep || static_cast<size_t>(entry.Info + entry.length - (sep + 1)) != packet.len ||
            memcmp(sep + 1, packet.info, packet.len) != 0)
            continue;
        entry.Channel = 0;
        break;
    }
    xSemaphoreGive(txQueueMutex);
    return suppress;
}

// A slot can be reused as soon as the radio has copied its frame. Keep
// power management awake through CAD and transmission after that handoff.
static bool txIdle()
{
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    bool idle = true;
    for (int i = 0; txQueue && i < PKGTXSIZE; ++i)
    {
        if (txQueue[i].Channel)
        {
            idle = false;
            break;
        }
    }
    xSemaphoreGive(txQueueMutex);
#ifdef RF2
    if (config.rf1_en && APRS_rf2TxBusy())
        return false;
#endif
    return idle && (!config.rf_en || !ax25_stateTx);
}

bool pkgTxPush(const char *info, size_t len, int dly, uint8_t Ch, const DigiKey *digi)
{
    // Queue consumers also read Info as a NUL-terminated TNC2 line.
    if (len >= sizeof(txQueue[0].Info))
    {
        status.dropCount++;
        log_w("TX: TNC2 line exceeds queue capacity (%u bytes)", len);
        return false;
    }
    if (!info || !memchr(info, '>', len))
        return false;
#ifdef RF2
    Ch &= RF_CHANNEL | INET_CHANNEL | RF2_CHANNEL;
#else
    Ch &= RF_CHANNEL | INET_CHANNEL;
#endif
    if (!txQueue || !Ch)
        return false;

    static int nextWrite = 0;
    bool queued = false;
    xSemaphoreTake(txQueueMutex, portMAX_DELAY);
    for (int n = 0; n < PKGTXSIZE; ++n)
    {
        const int i = (nextWrite + n) % PKGTXSIZE;
        if (!txQueue[i].Channel)
        {
            txQueueType &entry = txQueue[i];
            memcpy(entry.Info, info, len);
            entry.Info[len] = 0;
            entry.length = len;
            entry.Delay = dly > 0 ? dly : 0;
            entry.timeStamp = millis();
            entry.digi = digi ? *digi : DigiKey{};
            entry.Channel = Ch;
            nextWrite = (i + 1) % PKGTXSIZE;
            queued = true;
            break;
        }
    }
    xSemaphoreGive(txQueueMutex);
    if (!queued)
        log_w("TX queue full");
    return queued;
}

static bool sendQueuedInternet(const txQueueType &entry)
{
    if (config.aprs_port != 24580 && (entry.Info[0] == '0' || entry.Info[0] == '1'))
    {
        // Preserve one-shot CB UDP delivery, including DNS failures.
        if (aprsUDP.beginPacket("aprs.nakhonthai.net", 8081))
        {
            char packet[400];
            const int size = snprintf(packet, sizeof(packet), "user APRSCB pass 9123\n%s\r\n", entry.Info);
            aprsUDP.write((const uint8_t *)packet, size);
            aprsUDP.endPacket();
        }
        else
        {
            log_d("APRS-CB UDP send failed (DNS)");
        }
    }
    else
    {
        if (!aprsClient.writeLine(entry.Info, entry.length))
            return false;
    }
    log_d("TX->INET: %s", entry.Info);
    return true;
}

static void pkgTxSend()
{
    static uint32_t lastRfTxTime = 0;
#ifdef RF2
    static uint32_t lastRf2TxTime = 0;
#endif
    // Rotate after RF handoff so a newly reused low slot cannot starve an
    // older packet while the radio can accept only one packet per pass.
    static int nextSlot = 0;
    const int start = nextSlot;
    for (int n = 0; txQueue && n < PKGTXSIZE; ++n)
    {
        const int i = (start + n) % PKGTXSIZE;
        txQueueType &entry = txQueue[i];
        xSemaphoreTake(txQueueMutex, portMAX_DELAY);
        const uint8_t original = entry.Channel;
        xSemaphoreGive(txQueueMutex);
        if (!original)
            continue;

        // Only taskAPRS clears pending bits. Keep the slot occupied until
        // handoff completes, without holding the queue mutex across I/O.
        uint8_t pending = original;
        const uint32_t age = millis() - entry.timeStamp;
        if (age > 60000)
            pending = 0;
        else if (age <= entry.Delay)
            continue;

        if (!config.rf_en || config.rf_mode == RF_MODE_AIS)
            pending &= ~RF_CHANNEL;
        if (!config.igate_en)
            pending &= ~INET_CHANNEL;
        // Preserve RF-first ordering for packets routed to both outputs.
        if ((pending & INET_CHANNEL) && !(pending & RF_CHANNEL) && aprsClient.connected())
        {
            if (sendQueuedInternet(entry))
                pending &= ~INET_CHANNEL;
        }
        if ((pending & RF_CHANNEL) && !ax25_stateTx &&
            (uint32_t)(millis() - lastRfTxTime) >= config.tx_timeslot)
        {
            xSemaphoreTake(txQueueMutex, portMAX_DELAY);
            digiHistory.begin(entry.digi);
            xSemaphoreGive(txQueueMutex);
            log_d("TX->RF: %s", entry.Info);
            APRS_sendTNC2Pkt((uint8_t *)entry.Info, entry.length);
            // Encoding may reject the frame before the poll task sees it.
            if (!ax25_stateTx)
                aprs_tx_callback(false);
            if (config.trk_en)
                timeSleep = millis() + 5000;
            pending &= ~RF_CHANNEL;
            lastRfTxTime = millis();
            nextSlot = (i + 1) % PKGTXSIZE;
        }
#ifdef RF2
        if (!config.rf1_en || config.rf1_mode == RF_MODE_AIS)
            pending &= ~RF2_CHANNEL;
        if ((pending & RF2_CHANNEL) && !APRS_rf2TxBusy() &&
            (uint32_t)(millis() - lastRf2TxTime) >= config.tx_timeslot)
        {
            log_d("TX->RF2: %s", entry.Info);
            APRS_sendTNC2Pkt2((uint8_t *)entry.Info, entry.length);
            pending &= ~RF2_CHANNEL;
            lastRf2TxTime = millis();
            nextSlot = (i + 1) % PKGTXSIZE;
        }
#endif
        if (pending != original)
        {
            xSemaphoreTake(txQueueMutex, portMAX_DELAY);
            entry.Channel = pending;
            xSemaphoreGive(txQueueMutex);
        }
    }
}

uint8_t *packetData;
// Called by the AX.25 decoder in task context.
void aprs_msg_callback(struct AX25Msg *msg)
{
    rxPkgType pkg;
    pkg.rf = {rfch, rssi, snr, freqErr};
    pkg.annotate = afskSync;
    pkg.msg = *msg;
    // A single nonblocking send owns the copy or drops the newest frame.
    if (rxQueue && xQueueSend(rxQueue, &pkg, 0) == pdPASS)
        status.rxCount++;
    else
        status.dropCount++;
    status.allCount++;
    // igateTLM.RX++;
}

// Expand the tracker's optional report requests in taskAPRS. Use the
// dequeued copy as scratch and keep the complete input if any field fails.
static void prepareRxMessage(AX25Msg &out, rxPkgType &packet)
{
    AX25Msg &msg = packet.msg;
    out = msg;
    if (!packet.annotate || !msg.len || msg.len > AX25_MAX_INFO_LEN ||
        memchr(msg.info, 0, msg.len) || !memchr(msg.info, '?', msg.len))
        return;

    char *text = reinterpret_cast<char *>(msg.info);
    text[msg.len] = 0;
    const char *const requests[] = {"?RSSI", "?SNR", "?FREQ"};
    bool appended = false;
    for (unsigned i = 0; i < 3; ++i)
    {
        char *match = nullptr;
        for (char *p = text; (p = strstr(p, requests[i])); ++p)
            match = p;
        if (!match || match == text)
            continue;

        char field[40];
        const int n = i == 0 ? snprintf(field, sizeof(field), "[RSSI:%.1fdBm]", packet.rf.rssi)
                    : i == 1 ? snprintf(field, sizeof(field), "[SNR:%.1fdBm]", packet.rf.snr)
                             : snprintf(field, sizeof(field), "[FREQERR:%dHz]", (int)packet.rf.freqErr);
        const size_t remove = strlen(requests[i]);
        if (n <= 0 || (size_t)n >= sizeof(field) ||
            msg.len - remove + appended + n > AX25_MAX_INFO_LEN)
            return;
        memmove(match, match + remove, msg.len - (match - text) - remove);
        msg.len -= remove;
        if (appended)
            text[msg.len++] = ' ';
        memcpy(text + msg.len, field, n + 1);
        msg.len += n;
        appended = true;
    }
    if (appended)
    {
        memcpy(out.info, msg.info, msg.len + 1);
        out.len = msg.len;
    }
}

void printTime()
{
    struct tm tmstruct;
    getLocalTime(&tmstruct, 100);
    Serial.print("[");
    Serial.print(tmstruct.tm_hour);
    Serial.print(":");
    Serial.print(tmstruct.tm_min);
    Serial.print(":");
    Serial.print(tmstruct.tm_sec);
    Serial.print("]");
}

uint8_t gwRaw[PKGLISTSIZE][66];
uint8_t gwRawSize[PKGLISTSIZE];
int gwRaw_count = 0, gwRaw_idx_rd = 0, gwRaw_idx_rw = 0;

void pushGwRaw(uint8_t *raw, uint8_t size)
{
    if (gwRaw_count > PKGLISTSIZE)
        return;
    if (++gwRaw_idx_rw >= PKGLISTSIZE)
        gwRaw_idx_rw = 0;
    if (size > 65)
        size = 65;
    memcpy(&gwRaw[gwRaw_idx_rw][0], raw, size);
    gwRawSize[gwRaw_idx_rw] = size;
    gwRaw_count++;
}

uint8_t popGwRaw(uint8_t *raw)
{
    uint8_t size = 0;
    if (gwRaw_count <= 0)
        return 0;
    if (++gwRaw_idx_rd >= PKGLISTSIZE)
        gwRaw_idx_rd = 0;
    size = gwRawSize[gwRaw_idx_rd];
    memcpy(raw, &gwRaw[gwRaw_idx_rd][0], size);
    if (gwRaw_count > 0)
        gwRaw_count--;
    return size;
}

long oledSleepTimeout = 0;
bool showDisp = false;
RTC_DATA_ATTR uint8_t curTab;

void preTransmission()
{
    pinMode(config.modbus_de_gpio, OUTPUT);
    digitalWrite(config.modbus_de_gpio, 1);
}

void postTransmission()
{
    pinMode(config.modbus_de_gpio, OUTPUT);
    digitalWrite(config.modbus_de_gpio, 0);
}

#ifdef BLUETOOTH
void bluetooth_init()
{
    if (config.bt_master == true)
    {
#if !defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32C6)
        // Initialize BLE stack and Nordic UART service
        NimBLEDevice::init(config.bt_name);
        NimBLEDevice::getAdvertising()->setName(config.bt_name);
        // BLE Auth
        if (config.bt_pin > 0)
        {
            NimBLEDevice::setSecurityAuth(true, true, true); /** bonding, MITM, BLE secure connections */
            NimBLEDevice::setSecurityPasskey(config.bt_pin);
            NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY); /** Display only passkey */
            log_d("Bluetooth Security: Passkey %d", config.bt_pin);
        }
        NuSerial.begin_uuid(config.bt_uuid, config.bt_uuid_tx, config.bt_uuid_rx, 115200);
#else
#endif
    }
}
#endif

// 3 seconds WDT
#define WDT_TIMEOUT 30

// Allocate a zeroed buffer, preferring PSRAM when the board has it so the
// internal heap stays available for the network stack and TLS. Falls back to
// internal RAM (and returns NULL only when both are exhausted).
static void *allocPreferPsram(size_t size)
{
    void *ptr = NULL;
#ifdef BOARD_HAS_PSRAM
    ptr = ps_malloc(size);
#endif
    if (ptr == NULL)
        ptr = malloc(size);
    if (ptr != NULL)
        memset(ptr, 0, size);
    return ptr;
}

bool AFSKInitAct = false;
static MillisTimer maintenanceTimer;
void setup()
{
    // RF polling, serial and Bluetooth KISS can all produce decoded packets.
    static constexpr UBaseType_t rxDepth = 5;
    static StaticQueue_t rxControl;
    static uint8_t rxStorage[rxDepth * sizeof(rxPkgType)];
    rxQueue = xQueueCreateStatic(rxDepth, sizeof(rxPkgType), rxStorage, &rxControl);
    if (!rxQueue)
        log_e("RX packet queue unavailable");

    i2c0_mutex = xSemaphoreCreateMutex();
    i2c1_mutex = xSemaphoreCreateMutex();
#if defined OLED || defined ST7735_160x80
    static constexpr UBaseType_t displayDepth = 3;
    static StaticQueue_t displayQueue;
    static uint8_t displayStorage[displayDepth * sizeof(DisplayPacket)];
    dispBuffer = xQueueCreateStatic(displayDepth, sizeof(DisplayPacket), displayStorage, &displayQueue);
    if (!dispBuffer)
        log_e("RX display queue unavailable");
#endif
    // pinMode(19,INPUT);
    // pinMode(20,INPUT);
    //  byte *ptr;
    int BootReason = esp_reset_reason();
#ifdef BOARD_HAS_PSRAM
    psramAddToHeap();
#endif
    pkgList = (pkgListType *)allocPreferPsram(sizeof(pkgListType) * PKGLISTSIZE);
    Telemetry = (TelemetryType *)allocPreferPsram(sizeof(TelemetryType) * TLMLISTSIZE);
    txQueue = (txQueueType *)allocPreferPsram(sizeof(txQueueType) * PKGTXSIZE);
    msgQueue = (msgType *)allocPreferPsram(sizeof(msgType) * PKGLISTSIZE);
    if (pkgList == NULL || Telemetry == NULL || txQueue == NULL || msgQueue == NULL)
        log_e("Packet buffers allocation failed");

    // pinMode(9, INPUT_PULLUP); // BOOT Button
    if (LED_RX > -1)
        pinMode(LED_RX, OUTPUT);
    if (LED_TX > -1)
        pinMode(LED_TX, OUTPUT);

// pinMode(0, INPUT);
// pinMode(1, INPUT);
//  Set the CPU frequency to 80 MHz for power optimization
// setCpuFrequencyMhz(80);
#ifdef NAWS4
    setCpuFrequencyMhz(160);
#endif

#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2) || defined(NAWS4)
    setupPower();
#endif

#ifdef APRS_LORA_HT
    pinMode(0, INPUT);
    pinMode(1, INPUT);
    pinMode(2, INPUT);
    pinMode(38, INPUT);
    pinMode(40, INPUT);
    pinMode(48, INPUT);
    pinMode(45, INPUT);
    pinMode(3, ANALOG);
    pinMode(12, INPUT);
    pinMode(13, OUTPUT);
    pinMode(39, OUTPUT);
    digitalWrite(39, LOW);
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
#endif

#ifdef HELTEC_HTIT_TRACKER
    pinMode(2, INPUT_PULLUP); // ADC_Ctl
    digitalWrite(2, HIGH);
#elif defined(HELTEC_V3_GPS)
    pinMode(37, INPUT_PULLUP); // ADC_Ctl
    digitalWrite(37, HIGH);
#endif

    // Set up serial port
    // #ifdef CORE_DEBUG_LEVEL
    // Serial.begin(115200); // debug
    // #else
    // Serial.begin(9600);   // monitor
    //  #endif

    if (!LITTLEFS.begin(FORMAT_LITTLEFS_IF_FAILED))
    {
        log_d("LITTLEFS Mount Failed");
        // return;
    }
    else
    {
        log_d("File system mounted");
        log_d("Total space: %lu\n", LITTLEFS.totalBytes());
        log_d("Use space:  %lu\n\n", LITTLEFS.usedBytes());
    }
    
    if (!loadConfiguration("/default.cfg", config))
    {
        log_d("Factory Default");
        defaultConfig();
        saveConfiguration("/default.cfg", config);
    }

    // A hardware reset from the EN pin is reported as a power-on reset. Force
    // the soft-AP on for this boot only so the device stays reachable, while
    // keeping the saved WiFi settings untouched (the flag is never saved).
    wifiForceAP = (BootReason == ESP_RST_POWERON || BootReason == ESP_RST_EXT);
    if (wifiForceAP)
        log_d("Hardware reset detected: WiFi AP forced on for this boot");

    // I2C0 is the board bus shared by the OLED and the IP5306 PMU. Start it as
    // soon as the pins are known so both devices use the same bus instance.
#ifdef IP5306
    // The IP5306 is wired to I2C0, so the bus has to be enabled
    config.i2c_enable = true;
#endif
#ifdef OLED
    if (config.oled_enable)
    {
        config.i2c_enable = true; // OLED cannot work without I2C0
    }
#endif
    if (config.i2c_enable)
    {
        Wire.begin(config.i2c_sda_pin, config.i2c_sck_pin, config.i2c_freq);
    }

#ifdef IP5306
    // Writing SYS_CTL0 bit1 keeps the boost output enabled, so the IP5306 does
    // not cut the power when the board current drops below the light-load
    // shutdown threshold.
    ip5306Begin(Wire);
#endif

    Sleep_Activate = config.pwr_sleep_activate;
    PowerOn();

#ifdef SDCARD
    // SD Card on shared SPI bus with RF (MOSI/MISO/SCLK from config), CS=SD_CS(18), switch detect=SD_SW(48)
    pinMode(SD_SW, INPUT_PULLUP);
    pinMode(SD_CS, OUTPUT);
    digitalWrite(SD_CS, HIGH);
    lastState = (bool)digitalRead(SD_SW); // สถานะเริ่มต้นจากขา SD_SW
    if(lastState == LOW)
    {
        log_d("SD Card Switch Detect LOW");
        SPI.begin(config.rf_sclk_gpio, config.rf_miso_gpio, config.rf_mosi_gpio);
        if (!SD.begin(SD_CS, SPI, 4000000))
        {
            log_d("SD Card Mount Failed (CS:%d SW:%d)", SD_CS, SD_SW);
            sdCardMounted = false;
        }
        else
        {
            uint8_t sdType = SD.cardType();
            if (sdType == CARD_NONE)
            {
                log_d("No SD Card attached");
                sdCardMounted = false;
            }
            else
            {   
                sdCardMounted = true;
                log_d("SD Card mounted, Type: %d, Size: %llu MB", sdType, SD.cardSize() / (1024 * 1024));
            }
        }    
    }
    else
    {
        log_d("SD Card Switch Detect HIGH");
    }
#endif

    log_d("Start ESP32APRS_LoRa V%s", VERSION);

    // Reset diagnostics: a plain software restart (esp_restart) prints nothing,
    // so log why the chip came back up.
    switch (esp_reset_reason())
    {
    case ESP_RST_POWERON:
        log_d("Reset reason: power-on, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_SW:
        log_d("Reset reason: software restart, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_PANIC:
        log_e("Reset reason: panic, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_INT_WDT:
        log_e("Reset reason: interrupt watchdog, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_TASK_WDT:
        log_e("Reset reason: task watchdog, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_WDT:
        log_e("Reset reason: watchdog, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_BROWNOUT:
        log_e("Reset reason: brownout, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    case ESP_RST_DEEPSLEEP:
        log_d("Reset reason: deep sleep wake, free heap %u byte", (unsigned int)ESP.getFreeHeap());
        break;
    default:
        log_d("Reset reason: %d, free heap %u byte", (int)esp_reset_reason(), (unsigned int)ESP.getFreeHeap());
        break;
    }

    log_d("PSRAM: %s, size %u byte, free %u byte", psramFound() ? "found" : "NOT FOUND",
          (unsigned int)ESP.getPsramSize(), (unsigned int)ESP.getFreePsram());
    // Lets you confirm which firmware is actually running by comparing this
    // with the size of the .bin that was flashed.
    log_d("App size: %u byte, free sketch space %u byte",
          (unsigned int)ESP.getSketchSize(), (unsigned int)ESP.getFreeSketchSpace());
    // log_d("Push BOOT after 3 sec for Factory Default config.");

    // if (!EEPROM.begin(EEPROM_SIZE))
    // {
    //     log_d("failed to initialise EEPROM"); // delay(100000);
    // }
    // ตรวจสอบคอนฟิกซ์ผิดพลาด
    // ptr = (byte *)&config;
    // EEPROM.readBytes(1, ptr, sizeof(Configuration));
    // uint8_t chkSum = checkSum(ptr, sizeof(Configuration));
    // log_d("EEPROM Check %0Xh=%0Xh(%dByte)\n", EEPROM.read(0), chkSum, sizeof(Configuration));
    // if (EEPROM.read(0) != chkSum || EEPROM.read(0) == 0)
    // {
    //     log_d("CRC EEPROM Error!");
    //     log_d("Factory Default");
    //     defaultConfig();
    // }
#ifdef STRIP_PIN
    strip.begin();
    LED_Status(200, 200, 200);
#endif

#ifdef PCF85063
    // PCF85063 RTC shares the PMU I2C bus (Wire) and restores the clock at boot
    if (pcf85063Begin(Wire))
    {
        if (pcf85063LoadSystemTime())
        {
            // now() is valid from boot, so start the uptime reference here
            if (systemUptime == 0)
                systemUptime = time(NULL);
            struct tm tmstruct;
            getLocalTime(&tmstruct, 100);
            log_d("PCF85063 RTC time loaded: %04d-%02d-%02d %02d:%02d:%02d UTC",
                  tmstruct.tm_year + 1900, tmstruct.tm_mon + 1, tmstruct.tm_mday,
                  tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
        }
        else
        {
            log_d("PCF85063 RTC has no valid time");
        }
    }
#endif

    pinMode(BOOT_PIN, INPUT_PULLUP);

#ifdef PPPOS
    if (config.ppp_enable)
    {
        if (config.ppp_serial == 0)
        {
            config.uart0_enable = false;
        }
        else if (config.ppp_serial == 1)
        {
            config.uart1_enable = false;
        }
        else if (config.ppp_serial == 2)
        {
            config.uart2_enable = false;
        }
    }
#endif

#ifdef STRIP_PIN
    LED_Status(0, 0, 0);
#endif

#ifdef BUOY
    config.wifi_mode |= WIFI_AP_FIX;
    pinMode(BOOT_PIN, OUTPUT_OPEN_DRAIN);
    digitalWrite(BOOT_PIN, LOW);
    timeLEDoff = 500;
    timeLEDon = 10;
#else

#ifdef BV5DJ_BOARD
    pinMode(BUTTON_LEFT, INPUT_PULLUP);
    pinMode(BUTTON_RIGHT, INPUT_PULLUP);
    pinMode(BUTTON_UP, INPUT_PULLUP);
    pinMode(BUTTON_DOWN, INPUT_PULLUP);
    pinMode(SD_CS, OUTPUT);
    pinMode(GPS_PPS, INPUT_PULLUP);
    pinMode(KEEP_ALIVE, INPUT_PULLUP);
#endif
#endif

    // if (BootReason == ESP_RST_SW)
    // {
    //     delay(1000);
    //     // LED_Status(0, 0, 0);

    //     if (digitalRead(BOOT_PIN) == LOW)
    //     {
    //         defaultConfig();
    //         log_d("Manual Default configure!");
    //         while (digitalRead(BOOT_PIN) == LOW)
    //         {
    //             delay(500);
    //             // LED_Status(255, 255, 255);
    //             // delay(500);
    //             // LED_Status(0, 0, 0);
    //         }
    //     }
    // }

   
#if SOC_I2C_NUM > 1
    if (config.i2c1_enable)
    {
        Wire1.begin(config.i2c1_sda_pin, config.i2c1_sck_pin, config.i2c1_freq);
    }
#endif

    if (config.oled_enable)
    {
#ifdef OLED

        // I2C0 was started right after the configuration was loaded so the
        // OLED and the IP5306 PMU share the same bus.
        // pinMode(OLED_RESET,OUTPUT);
        // digitalWrite(OLED_RESET,HIGH);
        // delay(300);

// by default, we'll generate the high voltage from the 3.3v line internally! (neat!)
#ifdef SH1106
        display.begin(SH1106_SWITCHCAPVCC, SCREEN_ADDRESS, OLED_RESET > -1);
#else
        display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS, OLED_RESET > -1, false);
#endif

        // Initialising the UI will init the display too.
        if (BootReason != ESP_RST_DEEPSLEEP)
        {
            if (config.disp_flip)
                display.setRotation(2);
            else
                display.setRotation(0);
            display.clearDisplay();
            display.setTextColor(WHITE);

            display.setTextSize(1);
            display.setFont(&FreeSansBold9pt7b);

#ifdef SSD1306_72x40
            if (config.disp_flip)
                display.setRotation(2);
            else
                display.setRotation(0);
            display.clearDisplay();
            display.drawYBitmap(0, -4, LOGO, 48, 48, WHITE);
            display.display();
            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(50, 28, 20, 10, WHITE);
            display.display();
            delay(1000);
            LED_Status(0, 255, 0);
            display.fillRect(50, 16, 20, 10, WHITE);
            display.display();
            delay(1000);
            display.fillRect(50, 4, 20, 10, WHITE);
            display.display();
            delay(1000);
            // display.clearDisplay();
            // display.setCursor(3, 19);
            // display.printf("V%s%c", VERSION, VERSION_BUILD);
            // display.setCursor(5, 38);
            // display.print("@2024");
            // display.display();
            // delay(1000);
// display.drawYBitmap(0, 0, LOGO, 48, 48, WHITE);
// delay(3000);
#else

            display.setCursor(0, 15);
            display.print("APRS");
            display.setCursor(65, 32);
            display.print("LoRa");
            display.drawYBitmap(0, 16, LOGO, 48, 48, WHITE);
            display.drawRoundRect(52, 16, 75, 22, 3, WHITE);

            display.setFont();
            display.setTextColor(WHITE);

            display.setCursor(60, 5);
            display.printf("FW Ver %s%s", VERSION, VERSION_BUILD);
            display.setCursor(52, 42);
            display.print("BOOT Wait");
            display.display();
            // display.setCursor(60, 40);
            // display.printf("FW Ver %s%c", VERSION, VERSION_BUILD);
            // display.setCursor(65, 5);
            // display.print("Copy@2024");
            // display.display();

            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 3");
            display.display();
            delay(1000);
            LED_Status(0, 255, 0);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 2");
            display.display();
            delay(1000);
            display.fillRect(49, 49, 78, 8, 0);
            display.setCursor(70, 52);
            display.print("After 1");
            display.display();
            delay(1000);
#endif

            //             if (digitalRead(BOOT_PIN) == LOW)
            //             {
            //                 defaultConfig();
            //                 log_d("Manual Default configure!");
            // #ifdef OLED
            //                 display.clearDisplay();
            // #ifdef SSD1306_72x40
            //                 display.setCursor(5, 25);
            //                 display.print("RST!");
            // #else
            //                 display.setCursor(10, 22);
            //                 display.print("Factory Reset!");
            // #endif
            //                 display.display();
            // #endif
            //                 while (digitalRead(BOOT_PIN) == LOW)
            //                 {
            //                     delay(500);
            //                     LED_Status(255, 255, 255);
            //                     delay(500);
            //                     LED_Status(0, 0, 0);
            //                 }
            //             }
        }
        else
        {
            showDisp = true;
        }
        display.setFont();
        display.setTextColor(WHITE);
#else
#ifdef ST7735_160x80
        TFT_SPI.begin(ST7735_SCLK_Pin, -1, ST7735_MOSI_Pin, ST7735_CS_Pin);
        TFT_SPI.setFrequency(40000000);
        ledcAttach(ST7735_LED_K_Pin, 10000, 8);
        ledcWrite(ST7735_LED_K_Pin, config.disp_brightness);
        display.initR(ST7735_MODEL); // initialize a ST7735S chip, mini display
        if (config.disp_flip)
            display.setRotation(3);
        else
            display.setRotation(1);
#ifdef NV3022B3
        uint8_t madctl = 0;
        madctl = ST77XX_MADCTL_MY | ST77XX_MADCTL_RGB;
        display.sendCommand(ST77XX_MADCTL, &madctl, 1);
        display.invertDisplay(true);
#else
        display.invertDisplay(false);
#endif
        display.setAddrWindow(0, 0, 160, 80);
        display.enableDisplay(true);
        if (BootReason != ESP_RST_DEEPSLEEP)
        {
            display.fillScreen(ST77XX_BLACK);
            display.setTextSize(1);
            display.setFont(&FreeSansBold9pt7b);

            display.setTextColor(ST77XX_YELLOW);
            display.setCursor(10, 15);
            display.print("APRS");
            display.fillRoundRect(72, 16, 75, 22, 3, ST77XX_WHITE);
            display.setTextColor(ST77XX_RED);
            display.setCursor(85, 32);
            display.print("LoRa");
            display.drawYBitmap(10, 26, LOGO, 48, 48, ST77XX_BLUE);
            // display.drawRoundRect(72, 16, 75, 22, 3, ST77XX_WHITE);

            display.setFont();
            display.setTextColor(ST77XX_GREEN);

            display.setCursor(80, 50);
            display.printf("FW Ver %s%s", VERSION, VERSION_BUILD);
            display.setCursor(85, 5);
            display.print("Copy@2024");
            display.display();

            delay(1000);
            LED_Status(255, 0, 0);
            display.fillRect(69, 59, 50, 8, 0);
            display.setCursor(90, 60);
            display.print("3 Sec");
            display.display();

            delay(1000);
            // digitalWrite(LED_RX, HIGH);
            LED_Status(0, 255, 0);
            display.fillRect(69, 59, 50, 8, 0);
            display.setCursor(90, 60);
            display.print("2 Sec");
            display.display();

            delay(1000);
            LED_Status(0, 0, 255);
            display.fillRect(69, 59, 50, 8, 0);
            display.setCursor(90, 60);
            display.print("1 Sec");
            display.display();

            delay(1000);
            LED_Status(0, 0, 0);

            //             if (digitalRead(BOOT_PIN) == LOW)
            //             {
            //                 defaultConfig();
            //                 log_d("Manual Default configure!");
            // #ifdef ST7735_160x80
            //                 display.fillRect(69, 59, 50, 8, 0);
            //                 display.setCursor(70, 60);
            //                 display.print("Factory Reset!");
            //                 display.display();
            // #endif
            //                 while (digitalRead(BOOT_PIN) == LOW)
            //                 {
            //                     delay(500);
            //                     LED_Status(255, 255, 255);
            //                     delay(500);
            //                     LED_Status(0, 0, 0);
            //                 }
            //             }
        }
        else
        {
            showDisp = true;
        }
        LED_Status(0, 0, 0);
#endif

#endif
    }
    else
    {
        if (!config.pwr_en)
        {
            LED_Status(200, 0, 0);
            delay(1000);
            LED_Status(0, 200, 0);
            delay(1000);
            LED_Status(0, 0, 200);
            delay(1000);
        }
    }
    LED_Status(0, 0, 0);
    if (BootReason != ESP_RST_DEEPSLEEP)
    {
        pinMode(BOOT_PIN, INPUT_PULLUP);
        if (digitalRead(BOOT_PIN) == LOW)
        {
            defaultConfig();
            log_d("Manual Default configure!");
#ifdef OLED
            display.clearDisplay();
#ifdef SSD1306_72x40
            display.setCursor(5, 25);
            display.print("RST!");
#else
            display.setCursor(10, 22);
            display.print("Factory Reset!");
#endif
            display.display();
#endif
            while (digitalRead(BOOT_PIN) == LOW)
            {
                delay(500);
                LED_Status(255, 255, 255);
                delay(500);
                LED_Status(0, 0, 0);
            }
        }
    }
    LED_Status(0, 0, 0);

#if ARDUINO_USB_CDC_ON_BOOT
    Serial.begin(115200);
#endif
    if (config.uart0_enable)
    {
        pinMode(config.uart0_rx_gpio, INPUT_PULLUP); // Set RX pin to INPUT_PULLUP
        pinMode(config.uart0_tx_gpio, OUTPUT);       // Set TX pin to OUTPUT
        Serial0.begin(config.uart0_baudrate, SERIAL_8N1, config.uart0_rx_gpio, config.uart0_tx_gpio);
    }
    if (config.uart1_enable)
    {
        pinMode(config.uart1_rx_gpio, INPUT_PULLUP); // Set RX pin to INPUT_PULLUP
        pinMode(config.uart1_tx_gpio, OUTPUT);       // Set TX pin to OUTPUT
        Serial1.begin(config.uart1_baudrate, SERIAL_8N1, config.uart1_rx_gpio, config.uart1_tx_gpio);
    }
#if SOC_UART_NUM > 2
    if (config.uart2_enable)
    {
        pinMode(config.uart2_rx_gpio, INPUT_PULLUP); // Set RX pin to INPUT_PULLUP
        pinMode(config.uart2_tx_gpio, OUTPUT);       // Set TX pin to OUTPUT
        Serial2.begin(config.uart2_baudrate, SERIAL_8N1, config.uart2_rx_gpio, config.uart2_tx_gpio);
    }
#endif

    log_d("MODBUS config");
    if (config.modbus_enable)
    {
        if (config.modbus_channel == 1)
        {
            modbus.begin(config.modbus_address, Serial0);
        }
        else if (config.modbus_channel == 2)
        {
            modbus.begin(config.modbus_address, Serial1);
        }
#ifdef __XTENSA__
        else if (config.modbus_channel == 3)
        {
            modbus.begin(config.modbus_address, Serial2);
        }
#endif
        if (config.modbus_channel > 0 && config.modbus_channel < 4)
        {
            // Modbus slave ID 1
            if (config.modbus_de_gpio > -1)
            {
                pinMode(config.modbus_de_gpio, OUTPUT);
                // Callbacks allow us to configure the RS485 transceiver correctly
                modbus.preTransmission(preTransmission);
                modbus.postTransmission(postTransmission);
            }
        }
    }

    log_d("Free heap: %d", ESP.getHeapSize());

    if (config.oled_enable)
    {
#ifdef OLED
        if (xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(200)) == pdTRUE)
        {
            display.clearDisplay();
            display.setTextSize(1);
            display.display();
            xSemaphoreGive(i2c0_mutex);
        }
#elif defined(ST7735_160x80)
        display.fillScreen(ST77XX_BLACK);
        display.setTextSize(1);
        display.display();
#endif
    }

    showDisp = true;
    oledSleepTimeout = millis() + (config.oled_timeout * 1000);

    // enableLoopWDT();
    // enableCore0WDT();
    // enableCore1WDT();
    //     esp_task_wdt_config_t twdt_config = {
    //         .timeout_ms = 30000,                             // 30 seconds
    //         .idle_core_mask = (1 << portNUM_PROCESSORS) - 1, // Bitmask of all cores
    //         .trigger_panic = false,
    //     };
    // #if !defined(CONFIG_IDF_TARGET_ESP32C6)
    //     esp_task_wdt_init(&twdt_config); // enable panic so ESP32 restarts
    // #else
    //     esp_task_wdt_init(&twdt_config); // enable panic so ESP32 restarts
    // #endif

    oledSleepTimeout = millis() + (config.oled_timeout * 1000);
    AFSKInitAct = false;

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

    StandByTick = millis() + (config.pwr_stanby_delay * 1000);

    // Task 1
    xTaskCreatePinnedToCore(
        taskAPRS,        /* Function to implement the task */
        "taskAPRS",      /* Name of the task */
        STACK_TASK_APRS, /* Stack size in byte (ESP-IDF) */
        NULL,            /* Task input parameter */
        2,               /* Priority of the task */
        &taskAPRSHandle, /* Task handle. */
        0);              /* Core where the task should run */

// Task 2
#ifdef __XTENSA__
    xTaskCreatePinnedToCore(
        taskNetwork,        /* Function to implement the task */
        "taskNetwork",      /* Name of the task */
        STACK_TASK_NETWORK, /* Stack size in byte (ESP-IDF) */
        NULL,               /* Task input parameter */
        0,                  /* Priority of the task */
        &taskNetworkHandle, /* Task handle. */
        1);                 /* Core where the task should run */
#else
    xTaskCreatePinnedToCore(
        taskNetwork,        /* Function to implement the task */
        "taskNetwork",      /* Name of the task */
        STACK_TASK_NETWORK, /* Stack size in byte (ESP-IDF) */
        NULL,               /* Task input parameter */
        1,                  /* Priority of the task */
        &taskNetworkHandle, /* Task handle. */
        0);                 /* Core where the task should run */
#endif
    startSensorTask();

    xTaskCreatePinnedToCore(
        taskAPRSPoll,        /* Function to implement the task */
        "taskAPRSPoll",      /* Name of the task */
        STACK_TASK_APRSPOLL, /* Stack size in byte (ESP-IDF) */
        NULL,                /* Task input parameter */
        3,                   /* Priority of the task */
        &taskAPRSPollHandle, /* Task handle. */
        0);                  /* Core where the task should run */

    if (config.gnss_enable)
        gnssStartTask();

    // if (config.ext_tnc_enable || (config.wx_en && (config.wx_channel > 0 && config.wx_channel < 4)))
    if (config.ext_tnc_enable)
    {
        xTaskCreatePinnedToCore(
            taskSerial,        /* Function to implement the task */
            "taskSerial",      /* Name of the task */
            STACK_TASK_SERIAL, /* Stack size in byte (ESP-IDF) */
            NULL,              /* Task input parameter */
            6,                 /* Priority of the task */
            &taskSerialHandle, /* Task handle. */
            0);                /* Core where the task should run */
    }

    pinMode(BOOT_PIN, INPUT_PULLUP);
    // esp_task_wdt_add(taskAPRSPollHandle);
    //  esp_task_wdt_add(NULL);
    //  esp_task_wdt_status(NULL);
#ifdef APRS_LORA_HT
    attachInterrupt(ROTARY_ENCODER_A_PIN, doEncoder, CHANGE);
    attachInterrupt(ROTARY_ENCODER_B_PIN, doEncoder, CHANGE);
#endif

    maintenanceTimer.restart(millis(), 10000);
    upTimeStamp = millis() / 1000;
    autoResetTimeout = millis() + ((long)config.reset_timeout * 60000);

    if (config.gnss_enable)
        curTab = 0;
    else
        curTab = 6;
#ifdef APRS_LORA_HT
    encoder0PosPrev = encoder0Pos = curTab;
#endif
}

String getTimeStamp()
{
    char strtmp[50];
    time_t now;
    time(&now);
    struct tm *info = gmtime(&now);
    sprintf(strtmp, "%02d%02d%02dz", info->tm_mday, info->tm_hour, info->tm_min);
    return String(strtmp);
}

int pkgCount = 0;

float conv_coords(float in_coords)
{
    // Initialize the location.
    float f = in_coords;
    // Get the first two digits by turning f into an integer, then doing an integer divide by 100;
    // firsttowdigits should be 77 at this point.
    int firsttwodigits = ((int)f) / 100; // This assumes that f < 10000.
    float nexttwodigits = f - (float)(firsttwodigits * 100);
    float theFinalAnswer = (float)(firsttwodigits + nexttwodigits / 60.0);
    return theFinalAnswer;
}

void DD_DDDDDtoDDMMSS(float DD_DDDDD, int *DD, int *MM, int *SS)
{
    int32_t total = (int32_t)(fabsf(DD_DDDDD) * 6000.0f + 0.5f);
    *DD = total / 6000;
    *MM = (total % 6000) / 100;
    *SS = total % 100;
}

String compress_position(double nowLat, double nowLng, int alt_feed, double course, uint16_t spdKnot, char table, char symbol, bool gps)
{
    String str_comp = "";

    char aprs_position[16];
    memset(aprs_position, 0, sizeof(aprs_position));

    // APRS compressed position (APRS 1.0.1 spec, Appendix A)
    // Direct formula avoids the double→DMM_string→semicircles roundtrip that
    // causes ~1.66 km errors when decimal minutes truncate to imm=100 carry.
    long lat_val = (long)((90.0 - nowLat) * 380926.0 + 0.5);
    long lon_val = (long)((180.0 + nowLng) * 190463.0 + 0.5);
    if (lat_val < 0L) lat_val = 0L;
    if (lat_val > 68574960L) lat_val = 68574960L; // 91^4 - 1
    if (lon_val < 0L) lon_val = 0L;
    if (lon_val > 68574960L) lon_val = 68574960L;

    long tmp = lat_val;
    aprs_position[0] = '!' + tmp / 753571; tmp %= 753571; // 91^3
    aprs_position[1] = '!' + tmp / 8281;   tmp %= 8281;   // 91^2
    aprs_position[2] = '!' + tmp / 91;
    aprs_position[3] = '!' + tmp % 91;

    tmp = lon_val;
    aprs_position[4] = '!' + tmp / 753571; tmp %= 753571;
    aprs_position[5] = '!' + tmp / 8281;   tmp %= 8281;
    aprs_position[6] = '!' + tmp / 91;
    aprs_position[7] = '!' + tmp % 91;

    // Encode heading (course/4) and speed
    int c = (int)(course / 4.0);
    if (c < 0)
        c = 0;
    if (c > 90)
        c = 90; // cap into valid range

    // compute speed index (same formula as before) but cap it
    int s = 0;
    if (spdKnot > 0)
    {
        double tmp = log((double)spdKnot + 1.0) / log(1.08);
        if (tmp < 0)
            tmp = 0;
        s = (int)tmp;
    }
    else
    {
        s = 0;
    }
    if (s < 0)
        s = 0;
    if (s > 90)
        s = 90; // cap into safe range

    if ((spdKnot <= 5) && (alt_feed > 0) && config.trk_altitude)
    {
        if (gps)
        {
            // Send Altitude
            aprs_position[11] = (char)('!' + 0x30); // t current,GGA
            int alt = (int)alt_feed;
            int cs = 0;
            if (alt > 0)
            {
                cs = (int)(log((double)alt) / log(1.002));
            }
            if (cs < 0)
                cs = 0;
            int cc = cs / 91;
            int ss = cs - (cc * 91);
            if (ss > 90)
                ss = 90;
            if (cc > 90)
                cc = 90;
            aprs_position[9] = (char)('!' + cc);
            aprs_position[10] = (char)('!' + ss);
        }
        else
        {
            // Send Range
            aprs_position[11] = (char)('!' + 0x00);
            aprs_position[9] = '{'; // special case as original
            if (!config.rf_power)
            {
                s = 10;
            }
            else
            {
                s = 30;
            }
            if (s > 90)
                s = 90;
            aprs_position[10] = (char)('!' + s);
        }
    }
    else
    {
        // Normal: course and speed
        aprs_position[9] = (char)('!' + c);
        aprs_position[10] = (char)('!' + s);

        if (gps)
        {
            aprs_position[11] = (char)('!' + 0x20 + 0x18 + 0x06);
        }
        else
        {
            aprs_position[11] = (char)('!' + 0x00 + 0x18 + 0x06);
        }
    }

    aprs_position[12] = 0;     // terminator
    aprs_position[8] = symbol; // symbol code at index 8

    // Compose final: table char + compressed 12 bytes
    str_comp = String(table) + String(aprs_position);
    return str_comp;
}

#ifdef MQTT

WiFiClient espClient;
PubSubClient clientMQTT(espClient);

void mqtt_reconnect()
{
    // Loop until we're reconnected
    if (!clientMQTT.connected())
    {
        char strCID[13];
        uint64_t chipid = ESP.getEfuseMac();
        sprintf(strCID, "%04X%08X", (uint16_t)(chipid >> 32), (uint32_t)chipid);
        log_d("Attempting MQTT connection...");
        // Attempt to connect
        char idMqtt[50];
        sprintf(idMqtt, "%s", strCID);
        // if (strlen(config.wx_object) > 3)
        // {
        //     strcat(idMqtt, "_");
        //     strcat(idMqtt, config.wx_object);
        // }
        bool res = false;
        if (config.mqtt_user[0] != 0)
        {
            res = clientMQTT.connect(idMqtt, config.mqtt_user, config.mqtt_pass);
        }
        else
        {
            res = clientMQTT.connect(idMqtt);
        }
        if (res)
        {
            log_d("MQTT Connected");
            // Once connected, publish an announcement...
            char payload[20];
            // char topic[50];
            // if (strlen(config.wx_object) > 3)
            //     sprintf(topic, "/%s/status", config.wx_object);
            // else
            //     sprintf(topic, "/%s/status", config.wx_mycall);
            sprintf(payload, "Connected");

            clientMQTT.publish(config.mqtt_topic, payload);
            // ... and resubscribe
            clientMQTT.subscribe(config.mqtt_subscribe);
            delay(3000);
        }
        else
        {
            log_d("MQTT Failed, rc=%d ", clientMQTT.state());
        }
    }
}

void mqtt_callback(char *topic, byte *payload, unsigned int length)
{
    byte *payload_ptr = (byte *)calloc(1, length + 1);
    if (payload_ptr == NULL)
    {
        log_d("MQTT No memory");
        return;
    }
    memset(payload_ptr, 0, length + 1);
    memcpy(payload_ptr, payload, length);
    log_d("MQTT Message arrived on topic [%s] with length %d", topic, length);
    if (payload_ptr[0] == 'A' && payload_ptr[1] == 'T')
    {
        if (config.at_cmd_mqtt)
        {
            log_d("AT-Command received: %s", payload_ptr);
            String ret = handleATCommand(String((char *)payload_ptr));
            log_d("AT-Command response: %s", ret.c_str());
            clientMQTT.publish(config.mqtt_topic, ret.c_str());
        }
    }
    else
    {
        pkgTxPush((const char *)payload_ptr, length, 0, RF_CHANNEL);
    }
    free(payload_ptr);
}

#endif // MQTT

// String compress_position(double nowLat, double nowLng, int alt_feed, double course, uint16_t spdKnot, char table, char symbol, bool gps)

String compressMicE(char *destCallsign, float lat, float lon, uint16_t heading, uint16_t speed, uint8_t type, uint8_t *telem, size_t telemLen, char *grid, char *status, int32_t alt, char table, char symbol)
{
    String strRet = "";
    // sanity checks first
    if (((telemLen == 0) && (telem != NULL)) || ((telemLen != 0) && (telem == NULL)))
    {
        return strRet;
    }

    if ((telemLen != 0) && (telemLen != 2) && (telemLen != 5))
    {
        return strRet;
    }

    if ((telemLen > 0) && ((grid != NULL) || (status != NULL) || (alt != RADIOLIB_APRS_MIC_E_ALTITUDE_UNUSED)))
    {
        // can't have both telemetry and status
        return strRet;
    }

    // prepare buffers
    // char destCallsign[7];
    char info[200];
    size_t infoPos = 0;

    // the following is based on APRS Mic-E implementation by https://github.com/omegat
    // as discussed in https://github.com/jgromes/RadioLib/issues/430

    // convert float lat/lon to integer hundredths-of-minutes to avoid float
    // truncation errors at minute boundaries (e.g. 13.7333°→43.9998' truncates to 43 not 44)
    float lat_abs = abs(lat);
    int32_t lat_total = (int32_t)(lat_abs * 6000.0f + 0.5f);
    int lat_deg = lat_total / 6000;
    int lat_min = (lat_total % 6000) / 100;
    int lat_hun = lat_total % 100;

    float lon_abs = abs(lon);
    int32_t lon_total = (int32_t)(lon_abs * 6000.0f + 0.5f);
    int32_t lon_deg = lon_total / 6000;
    int32_t lon_min = (lon_total % 6000) / 100;
    int32_t lon_hun = lon_total % 100;

    destCallsign[0] = lat_deg / 10;
    destCallsign[1] = lat_deg % 10;
    destCallsign[2] = lat_min / 10;
    destCallsign[3] = lat_min % 10;
    destCallsign[4] = lat_hun / 10;
    destCallsign[5] = lat_hun % 10;

    // next, add the extra bits
    if (type & 0x04)
    {
        destCallsign[0] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (type & 0x02)
    {
        destCallsign[1] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (type & 0x01)
    {
        destCallsign[2] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (lat >= 0)
    {
        destCallsign[3] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (lon_deg >= 100 || lon_deg < 10)
    {
        destCallsign[4] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    if (lon < 0)
    {
        destCallsign[5] += RADIOLIB_APRS_MIC_E_DEST_BIT_OFFSET;
    }
    destCallsign[6] = '\0';

    // now convert to Mic-E characters to get the "callsign"
    for (uint8_t i = 0; i < 6; i++)
    {
        if (destCallsign[i] <= 9)
        {
            destCallsign[i] += '0';
        }
        else
        {
            destCallsign[i] += ('A' - 10);
        }
    }

    // setup the information field
    info[infoPos++] = RADIOLIB_APRS_MIC_E_GPS_DATA_CURRENT;

    // encode the longtitude
    if (lon_deg <= 9)
    {
        info[infoPos++] = lon_deg + 118;
    }
    else if (lon_deg <= 99)
    {
        info[infoPos++] = lon_deg + 28;
    }
    else if (lon_deg <= 109)
    {
        info[infoPos++] = lon_deg + 8;
    }
    else
    {
        info[infoPos++] = lon_deg - 72;
    }

    if (lon_min <= 9)
    {
        info[infoPos++] = lon_min + 88;
    }
    else
    {
        info[infoPos++] = lon_min + 28;
    }

    info[infoPos++] = lon_hun + 28;

    // now the speed and heading - this gets really weird
    int32_t speed_hun_ten = speed / 10;
    int32_t speed_uni = speed % 10;
    int32_t head_hun = heading / 100;
    int32_t head_ten_uni = heading % 100;

    info[infoPos++] = speed_hun_ten + 'l';

    info[infoPos++] = speed_uni * 10 + head_hun + 32;
    info[infoPos++] = head_ten_uni + 28;
    info[infoPos++] = symbol;
    info[infoPos++] = table;

    // onto the optional stuff - check telemetry first
    if (telemLen > 0)
    {
        if (telemLen == 2)
        {
            info[infoPos++] = RADIOLIB_APRS_MIC_E_TELEMETRY_LEN_2;
        }
        else
        {
            info[infoPos++] = RADIOLIB_APRS_MIC_E_TELEMETRY_LEN_5;
        }
        for (uint8_t i = 0; i < telemLen; i++)
        {
            sprintf(&(info[infoPos]), "%02X", telem[i]);
            infoPos += 2;
        }
    }
    else
    {
        if (grid != NULL)
        {
            memcpy(&(info[infoPos]), grid, strlen(grid));
            infoPos += strlen(grid);
            info[infoPos++] = '/';
            info[infoPos++] = 'G';
        }
        if (status != NULL)
        {
            info[infoPos++] = ' ';
            memcpy(&(info[infoPos]), status, strlen(status));
            infoPos += strlen(status);
        }
        if (alt > RADIOLIB_APRS_MIC_E_ALTITUDE_UNUSED)
        {
            // altitude is offset by -10 km
            int32_t alt_val = alt + 10000;

            // ... and encoded in base 91 for some reason
            info[infoPos++] = (alt_val / 8281) + 33;
            info[infoPos++] = ((alt_val % 8281) / 91) + 33;
            info[infoPos++] = ((alt_val % 8281) % 91) + 33;
            info[infoPos++] = '}';
        }
    }
    info[infoPos++] = '\0';

    strRet = String(info);
    return strRet;
}

String trk_gps_postion(String comment)
{
    String rawData = "";
    String lat, lon;
    double nowLat, nowLng;
    char rawTNC[300];
    char aprs_table, aprs_symbol;
    // char timestamp[10];
    struct tm tmstruct;
    double dist, course, speed;
    time_t nowTime;

    memset(rawTNC, 0, sizeof(rawTNC));
    // getLocalTime(&tmstruct, 5000);
    // sprintf(timestamp, "%02d%02d%02d%02d", (tmstruct.tm_mon + 1), tmstruct.tm_mday, tmstruct.tm_hour, tmstruct.tm_min);
    time(&nowTime);
    // nowTime = gps.time.value();
    if (lastTimeStamp == 0)
        lastTimeStamp = nowTime;

    // lastTimeStamp=10000;
    // nowTime=lastTimeStamp+1800;
    time_t tdiff = nowTime - lastTimeStamp;

    // aprs_table = config.aprs_table;
    // aprs_symbol = config.aprs_symbol;
    if (config.trk_smartbeacon)
    {
        if (SB_SPEED < config.trk_lspeed)
        {
            aprs_table = config.trk_symstop[0];
            aprs_symbol = config.trk_symstop[1];
            SB_SPEED = 0;
        }
        else
        {
            aprs_table = config.trk_symmove[0];
            aprs_symbol = config.trk_symmove[1];
        }
    }
    else
    {
        aprs_table = config.trk_symbol[0];
        aprs_symbol = config.trk_symbol[1];
    }

    if (gps.location.isValid()) // && (gps.hdop.hdop() < 10.0))
    {
        nowLat = gps.location.lat();
        nowLng = gps.location.lng();

        uint16_t spdKnot;
        if (LastLng == 0 || LastLat == 0)
        {
            course = gps.course.deg();
            spdKnot = (uint16_t)gps.speed.knots();
        }
        else
        {
            dist = aprsParse.distance(LastLng, LastLat, nowLng, nowLat);
            course = aprsParse.direction(LastLng, LastLat, nowLng, nowLat);
            if (dist > 50.0F)
                dist = 0;
            if (tdiff > 10 && (nowTime > lastTimeStamp))
                speed = dist / ((double)tdiff / 3600);
            else
                speed = 0.0F;

            if (speed > 999)
                speed = 999.0F;
            // uint16_t spdMph=(uint16_t)(speed / 1.609344);
            spdKnot = (uint16_t)(speed * 0.53996F);
            if (spdKnot > 94)
                spdKnot = 0;
        }

        LastLat = nowLat;
        LastLng = nowLng;
        lastTimeStamp = nowTime;

        if (config.trk_compress)
        { // Compress DATA

            // String compPosition = compress_position(nowLat, nowLng, gps.altitude.feet(), course, spdKnot, aprs_table, aprs_symbol, (gps.satellites.value() > 3));
            //  ESP_LOGE("GPS", "Compress=%s", aprs_position);
            if ((strlen(config.trk_item) >= 3) || (config.trk_timestamp) || (config.trk_mice_type == 8))
            {
                String compPosition = compress_position(nowLat, nowLng, gps.altitude.feet(), course, spdKnot, aprs_table, aprs_symbol, (gps.satellites.value() > 3));
                char object[10];
                memset(object, 0x20, 10);
                memcpy(object, config.trk_item, strlen(config.trk_item));
                object[9] = 0;
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(rawTNC, ";%s*%s%s", object, timeStamp, compPosition.c_str());
                }
                else if(strlen(config.trk_item) >= 3)
                {
                    sprintf(rawTNC, ")%s!%s", config.trk_item, compPosition.c_str());
                }else
                {
                    sprintf(rawTNC, "!%s", compPosition.c_str());
                }
            }
            else
            {
                char destCallsign[8];
                String compPosition = compressMicE(destCallsign, nowLat, nowLng, (uint16_t)course, spdKnot, config.trk_mice_type, NULL, 0, NULL, NULL, (int32_t)gps.altitude.meters(), aprs_table, aprs_symbol);
                String tnc2Raw = "";
                char *strtmp = (char *)calloc(300, sizeof(char));
                if (strtmp)
                {
                    memset(strtmp, 0, 300);
                    if (config.trk_ssid == 0)
                        sprintf(strtmp, "%s>%s", config.trk_mycall, destCallsign);
                    else
                        sprintf(strtmp, "%s-%d>%s", config.trk_mycall, config.trk_ssid, destCallsign);
                    tnc2Raw = String(strtmp);
                    free(strtmp);
                }
                if (config.trk_path < 5)
                {
                    if (config.trk_path > 0)
                        tnc2Raw += "-" + String(config.trk_path);
                }
                else
                {
                    tnc2Raw += ",";
                    tnc2Raw += getPath(config.trk_path);
                }
                tnc2Raw += ":";
                tnc2Raw += String(compPosition);
                tnc2Raw += comment + String(config.trk_comment);
                return tnc2Raw;
            }
        }
        else
        { // None compress DATA
            int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
            char lon_ew = 'E';
            char lat_ns = 'N';
            if (nowLat < 0)
                lat_ns = 'S';
            if (nowLng < 0)
                lon_ew = 'W';
            DD_DDDDDtoDDMMSS(nowLat, &lat_dd, &lat_mm, &lat_ss);
            DD_DDDDDtoDDMMSS(nowLng, &lon_dd, &lon_mm, &lon_ss);
            char csd_spd[8];
            memset(csd_spd, 0, sizeof(csd_spd));
            sprintf(csd_spd, "%03d/%03d", (int)gps.course.deg(), (int)gps.speed.knots());
            if (strlen(config.trk_item) >= 3)
            {
                char object[10];
                memset(object, 0x20, 10);
                memcpy(object, config.trk_item, strlen(config.trk_item));
                object[9] = 0;
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(rawTNC, ";%s*%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", object, timeStamp, lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
                else
                {
                    sprintf(rawTNC, ")%s!%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", config.trk_item, lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
            }
            else
            {
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(rawTNC, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", timeStamp, lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
                else
                {
                    sprintf(rawTNC, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c%s", lat_dd, lat_mm, lat_ss, lat_ns, aprs_table, lon_dd, lon_mm, lon_ss, lon_ew, aprs_symbol, csd_spd);
                }
            }
            if (config.trk_altitude)
            {

                if (gps.altitude.isValid())
                {
                    char strAltitude[10];
                    memset(strAltitude, 0, sizeof(strAltitude));
                    sprintf(strAltitude, "/A=%06d", (int)gps.altitude.feet());
                    strcat(rawTNC, strAltitude);
                }
            }
        }
    }
    else
    {
        sprintf(rawTNC, ">%s ", config.trk_item);
    }

    String tnc2Raw = "";
    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.trk_ssid == 0)
            sprintf(strtmp, "%s>APE32A", config.trk_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32A", config.trk_mycall, config.trk_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.trk_path < 5)
    {
        if (config.trk_path > 0)
            tnc2Raw += "-" + String(config.trk_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.trk_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(rawTNC);
    tnc2Raw += comment + String(config.trk_comment);
    return tnc2Raw;
}

String trk_fix_position(String comment)
{
    char loc[100];
    String tnc2Raw = "";
    memset(loc, 0, sizeof(loc));
    if (config.trk_compress)
    { // Compress DATA

        //String compPosition = compress_position(config.trk_lat, config.trk_lon, (int)(config.trk_alt * 3.28F), 0, 0, config.trk_symbol[0], config.trk_symbol[1], true);
        // ESP_LOGE("GPS", "Compress=%s", aprs_position);
        if ((strlen(config.trk_item) >= 3) || (config.trk_timestamp) || (config.trk_mice_type == 8))
            {
                String compPosition = compress_position(config.trk_lat, config.trk_lon, (int)(config.trk_alt * 3.28F), 0, 0, config.trk_symbol[0], config.trk_symbol[1], true);
                char object[10];
                memset(object, 0x20, 10);
                memcpy(object, config.trk_item, strlen(config.trk_item));
                object[9] = 0;
                if (config.trk_timestamp)
                {
                    String timeStamp = getTimeStamp();
                    sprintf(loc, ";%s*%s%s", object, timeStamp, compPosition.c_str());
                }
                else if(strlen(config.trk_item) >= 3)
                {
                    sprintf(loc, ")%s!%s", config.trk_item, compPosition.c_str());
                }else
                {
                    sprintf(loc, "!%s", compPosition.c_str());
                }
            }
            else
            {
                char destCallsign[8];
                String compPosition = compressMicE(destCallsign, config.trk_lat, config.trk_lon, 0, 0, config.trk_mice_type, NULL, 0, NULL, NULL, (int32_t)gps.altitude.meters(), config.trk_symbol[0], config.trk_symbol[1]);
                String tnc2Raw = "";
                char *strtmp = (char *)calloc(300, sizeof(char));
                if (strtmp)
                {
                    memset(strtmp, 0, 300);
                    if (config.trk_ssid == 0)
                        sprintf(strtmp, "%s>%s", config.trk_mycall, destCallsign);
                    else
                        sprintf(strtmp, "%s-%d>%s", config.trk_mycall, config.trk_ssid, destCallsign);
                    tnc2Raw = String(strtmp);
                    free(strtmp);
                }
                if (config.trk_path < 5)
                {
                    if (config.trk_path > 0)
                        tnc2Raw += "-" + String(config.trk_path);
                }
                else
                {
                    tnc2Raw += ",";
                    tnc2Raw += getPath(config.trk_path);
                }
                tnc2Raw += ":";
                tnc2Raw += String(compPosition);
                tnc2Raw += comment + String(config.trk_comment);
                return tnc2Raw;
            }
    }
    else
    {
        int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;

        char lon_ew = 'E';
        char lat_ns = 'N';
        if (config.trk_lat < 0)
            lat_ns = 'S';
        if (config.trk_lon < 0)
            lon_ew = 'W';

        DD_DDDDDtoDDMMSS(config.trk_lat, &lat_dd, &lat_mm, &lat_ss);
        DD_DDDDDtoDDMMSS(config.trk_lon, &lon_dd, &lon_mm, &lon_ss);

        if (strlen(config.trk_item) >= 3)
        {
            char object[10];
            memset(object, 0x20, 10);
            memcpy(object, config.trk_item, strlen(config.trk_item));
            object[9] = 0;
            if (config.trk_timestamp)
            {
                String timeStamp = getTimeStamp();
                sprintf(loc, ";%s*%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", object, timeStamp, lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
            else
            {
                sprintf(loc, ")%s!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", config.trk_item, lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
        }
        else
        {
            if (config.trk_timestamp)
            {
                String timeStamp = getTimeStamp();
                sprintf(loc, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", timeStamp, lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
            else
            {
                sprintf(loc, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", lat_dd, lat_mm, lat_ss, lat_ns, config.trk_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.trk_symbol[1]);
            }
        }

        if (config.trk_alt > 0)
        {
            char strAltitude[12];
            memset(strAltitude, 0, sizeof(strAltitude));
            sprintf(strAltitude, "/A=%06d", (int)(config.trk_alt * 3.28F));
            strcat(loc, strAltitude);
        }
    }

    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.trk_ssid == 0)
            snprintf(strtmp, 300, "%s>APE32A", config.trk_mycall);
        else
            snprintf(strtmp, 300, "%s-%d>APE32A", config.trk_mycall, config.trk_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.trk_path < 5)
    {
        if (config.trk_path > 0)
            tnc2Raw += "-" + String(config.trk_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.trk_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    tnc2Raw += comment + String(config.trk_comment);
    return tnc2Raw;
}

String igate_position(double lat, double lon, double alt, String comment)
{
    String tnc2Raw = "";
    int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
    char loc[100];
    char lon_ew = 'E';
    char lat_ns = 'N';
    if (lat < 0)
        lat_ns = 'S';
    if (lon < 0)
        lon_ew = 'W';
    memset(loc, 0, sizeof(loc));
    DD_DDDDDtoDDMMSS(lat, &lat_dd, &lat_mm, &lat_ss);
    DD_DDDDDtoDDMMSS(lon, &lon_dd, &lon_mm, &lon_ss);
    char strAltitude[12];
    memset(strAltitude, 0, sizeof(strAltitude));
    if (alt > 0)
    {
        sprintf(strAltitude, "/A=%06d", (int)(alt * 3.28F));
    }
    if (strlen(config.igate_object) >= 3)
    {
        char object[10];
        memset(object, 0x20, 10);
        memcpy(object, config.igate_object, strlen(config.igate_object));
        object[9] = 0;
        if (config.igate_timestamp)
        {
            String timeStamp = getTimeStamp();
            sprintf(loc, ";%s*%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", object, timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
        else
        {
            sprintf(loc, ")%s!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", config.igate_object, lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
    }
    else
    {
        if (config.igate_timestamp)
        {
            String timeStamp = getTimeStamp();
            sprintf(loc, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
        else
        {
            sprintf(loc, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", lat_dd, lat_mm, lat_ss, lat_ns, config.igate_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.igate_symbol[1]);
        }
    }
    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.igate_ssid == 0)
            sprintf(strtmp, "%s>APE32L", config.igate_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32L", config.igate_mycall, config.igate_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.igate_path < 5)
    {
        if (config.igate_path > 0)
            tnc2Raw += "-" + String(config.igate_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.igate_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    tnc2Raw += String(config.igate_phg) + String(strAltitude);
    return tnc2Raw;
}

String digi_position(double lat, double lon, double alt, String comment)
{
    String tnc2Raw = "";
    int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
    char loc[100];
    char lon_ew = 'E';
    char lat_ns = 'N';
    if (lat < 0)
        lat_ns = 'S';
    if (lon < 0)
        lon_ew = 'W';
    memset(loc, 0, sizeof(loc));
    DD_DDDDDtoDDMMSS(lat, &lat_dd, &lat_mm, &lat_ss);
    DD_DDDDDtoDDMMSS(lon, &lon_dd, &lon_mm, &lon_ss);
    char strAltitude[12];
    memset(strAltitude, 0, sizeof(strAltitude));
    if (alt > 0)
    {
        sprintf(strAltitude, "/A=%06d", (int)(alt * 3.28F));
    }
    if (config.digi_timestamp)
    {
        String timeStamp = getTimeStamp();
        sprintf(loc, "/%s%02d%02d.%02d%c%c%03d%02d.%02d%c%c", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, config.digi_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.digi_symbol[1]);
    }
    else
    {
        sprintf(loc, "!%02d%02d.%02d%c%c%03d%02d.%02d%c%c", lat_dd, lat_mm, lat_ss, lat_ns, config.digi_symbol[0], lon_dd, lon_mm, lon_ss, lon_ew, config.digi_symbol[1]);
    }
    char *strtmp = (char *)calloc(300, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 300);
        if (config.digi_ssid == 0)
            sprintf(strtmp, "%s>APE32L", config.digi_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32L", config.digi_mycall, config.digi_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }
    if (config.digi_path < 5)
    {
        if (config.digi_path > 0)
            tnc2Raw += "-" + String(config.digi_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.digi_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    tnc2Raw += String(config.digi_phg) + String(strAltitude);
    return tnc2Raw;
}

void tracker_status(char *text)
{
    char name[50];
    memset(name, 0, 50);
    if (config.trk_ssid > 0)
        sprintf(name, "%s-%d>APE32L", config.trk_mycall, config.trk_ssid);
    else
        sprintf(name, "%s>APE32L", config.trk_mycall);

    String tnc2Raw = String(name);
    if (config.trk_path < 5)
    {
        if (config.trk_path > 0)
            tnc2Raw += "-" + String(config.trk_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.trk_path);
    }
    tnc2Raw += ":>";
    tnc2Raw += String(text);

    uint8_t SendMode = 0;
    if (config.trk_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.trk_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.trk_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(tnc2Raw.c_str(), tnc2Raw.length(), 0, SendMode);
}

void igate_status(char *text)
{
    char name[50];
    memset(name, 0, 50);
    if (config.igate_ssid > 0)
        sprintf(name, "%s-%d>APE32L", config.igate_mycall, config.igate_ssid);
    else
        sprintf(name, "%s>APE32L", config.igate_mycall);

    String tnc2Raw = String(name);
    if (config.igate_path < 5)
    {
        if (config.igate_path > 0)
            tnc2Raw += "-" + String(config.igate_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.igate_path);
    }
    tnc2Raw += ":>";
    tnc2Raw += String(text);

    uint8_t SendMode = 0;
    if (config.igate_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.igate_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.igate_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(tnc2Raw.c_str(), tnc2Raw.length(), 0, SendMode);
}

void digi_status(char *text)
{
    char name[50];
    memset(name, 0, 50);
    if (config.digi_ssid > 0)
        sprintf(name, "%s-%d>APE32L", config.digi_mycall, config.digi_ssid);
    else
        sprintf(name, "%s>APE32L", config.digi_mycall);

    String tnc2Raw = String(name);
    if (config.digi_path < 5)
    {
        if (config.digi_path > 0)
            tnc2Raw += "-" + String(config.digi_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.digi_path);
    }
    tnc2Raw += ":>";
    tnc2Raw += String(text);

    uint8_t SendMode = 0;
    if (config.digi_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.digi_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.digi_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(tnc2Raw.c_str(), tnc2Raw.length(), 0, SendMode);
}

String wx_report(double lat, double lon, double alt, String comment)
{
    String tnc2Raw = "";
    int lat_dd, lat_mm, lat_ss, lon_dd, lon_mm, lon_ss;
    char loc[100];
    char lon_ew = 'E';
    char lat_ns = 'N';
    if (lat < 0)
        lat_ns = 'S';
    if (lon < 0)
        lon_ew = 'W';
    memset(loc, 0, sizeof(loc));
    DD_DDDDDtoDDMMSS(lat, &lat_dd, &lat_mm, &lat_ss);
    DD_DDDDDtoDDMMSS(lon, &lon_dd, &lon_mm, &lon_ss);
    // char strAltitude[12];
    // memset(strAltitude, 0, sizeof(strAltitude));
    // if (alt > 0)
    // {
    //     sprintf(strAltitude, "/A=%06d", (int)(alt * 3.28F));
    // }
    if (config.wx_gps)
    {
        if (gps.satellites.value() > 5 && gps.hdop.hdop() < 5)
            mslAltitude = alt;
    }
    else
    {
        mslAltitude = alt;
    }
    if (strlen(config.wx_object) >= 3)
    {
        char object[10];
        memset(object, 0x20, 10);
        memcpy(object, config.wx_object, strlen(config.wx_object));
        object[9] = 0;
        config.wx_timestamp = true; // Force timestamp for wx report
                                    // if (config.wx_timestamp)
                                    // {
        String timeStamp = getTimeStamp();
        sprintf(loc, ";%s*%s%02d%02d.%02d%c/%03d%02d.%02d%c_", object, timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
        // }
        // else
        // {
        //     sprintf(loc, ")%s!%02d%02d.%02d%c/%03d%02d.%02d%c_", config.wx_object, lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
        // }
    }
    else
    {
        if (config.wx_timestamp)
        {
            String timeStamp = getTimeStamp();
            sprintf(loc, "@%s%02d%02d.%02d%c/%03d%02d.%02d%c_", timeStamp.c_str(), lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
        }
        else
        {
            sprintf(loc, "!%02d%02d.%02d%c/%03d%02d.%02d%c_", lat_dd, lat_mm, lat_ss, lat_ns, lon_dd, lon_mm, lon_ss, lon_ew);
        }
    }
    char *strtmp = (char *)calloc(500, sizeof(char));
    if (strtmp)
    {
        memset(strtmp, 0, 500);
        if (config.wx_ssid == 0)
            sprintf(strtmp, "%s>APE32L", config.wx_mycall);
        else
            sprintf(strtmp, "%s-%d>APE32L", config.wx_mycall, config.wx_ssid);
        tnc2Raw = String(strtmp);
        free(strtmp);
    }

    if (config.wx_path < 5)
    {
        if (config.wx_path > 0)
            tnc2Raw += "-" + String(config.wx_path);
    }
    else
    {
        tnc2Raw += ",";
        tnc2Raw += getPath(config.wx_path);
    }
    tnc2Raw += ":";
    tnc2Raw += String(loc);
    char WxRaw[500];
    memset(WxRaw, 0, 500);
    getRawWx(&WxRaw[0]);
    tnc2Raw += String(WxRaw);
    tnc2Raw += comment + String(config.wx_comment);
    return tnc2Raw;
}

int packet2Raw(String &tnc2, AX25Msg &Packet)
{
    if (Packet.len < 5)
        return 0;
    tnc2 = String(Packet.src.call);
    if (Packet.src.ssid > 0)
    {
        tnc2 += String(F("-"));
        tnc2 += String(Packet.src.ssid);
    }
    tnc2 += String(F(">"));
    tnc2 += String(Packet.dst.call);
    if (Packet.dst.ssid > 0)
    {
        tnc2 += String(F("-"));
        tnc2 += String(Packet.dst.ssid);
    }
    for (int i = 0; i < Packet.rpt_count; i++)
    {
        tnc2 += String(",");
        tnc2 += String(Packet.rpt_list[i].call);
        if (Packet.rpt_list[i].ssid > 0)
        {
            tnc2 += String("-");
            tnc2 += String(Packet.rpt_list[i].ssid);
        }
        if (Packet.rpt_flags & (1 << i))
            tnc2 += "*";
    }
    tnc2 += String(F(":"));
    tnc2.concat((const char *)Packet.info, Packet.len);

    return tnc2.length();
}

uint8_t led_pin = BOOT_PIN;

#ifdef BUOY
// Declare an array named letters that holds addresses of string literals
// (i.e. an array of pointers to strings composed of dots and dashes)
// Done to preserve memory because strings are not equal in size. A 2D array
// would be a waste of space.
const char *letters[] = {
    // The letters A-Z in Morse code
    ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..",
    ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.",
    "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};

const char *numbers[] = {
    // The numbers 0-9 in Morse code
    "-----", ".----", "..---", "...--", "....-", ".....", "-....",
    "--...", "---..", "----."};

unsigned int dot_duration = 100;
bool done = false;

/**
 *  Flashes the dot or dash in the Morse code
 *  @param dot_or_dash character that is a dot or a dash
 */
void flash_dot_or_dash(char dot_or_dash)
{

    // Make the LED shine
    digitalWrite(led_pin, LOW);

    if (dot_or_dash == '.')
    { // If it is a dot
        // delay(dot_duration);
        vTaskDelay(dot_duration / portTICK_PERIOD_MS);
    }
    else
    { // Has to be a dash...equal to three dots
        // delay(dot_duration * 3);
        vTaskDelay(dot_duration * 3 / portTICK_PERIOD_MS);
    }

    // Turn the LED off
    digitalWrite(led_pin, HIGH);

    // Give space between parts of the same letter...equal to one dot
    // delay(dot_duration);
    vTaskDelay(dot_duration / portTICK_PERIOD_MS);
}

/**
 *  Flashes the Morse code for the input letter or number
 *  @param morse_code pointer to the morse code
 */
void flash_morse_code(const char *morse_code)
{

    unsigned int i = 0;

    // Read the dots and dashes and flash accordingly
    while (morse_code[i] != '\0')
    {
        flash_dot_or_dash(morse_code[i]);
        i++;
        if (i > 7)
            break;
    }

    // Space between two letters is equal to three dots
    // delay(dot_duration * 3);
    vTaskDelay(dot_duration * 3 / portTICK_PERIOD_MS);
}

void flash_morse_text(char *text, size_t len)
{
    char ch;
    for (int i = 0; i < len; i++)
    {
        ch = text[i];
        // Check for uppercase letters
        if (ch >= 'A' && ch <= 'Z')
        {
            // Serial.println(ch);
            flash_morse_code(letters[ch - 'A']);
        }
        // Check for lowercase letters
        else if (ch >= 'a' && ch <= 'z')
        {
            // Serial.println(ch);
            flash_morse_code(letters[ch - 'a']);
        }
        // Check for numbers
        else if (ch >= '0' && ch <= '9')
        {
            // Serial.println(ch);
            flash_morse_code(numbers[ch - '0']);
        }
        // Check for space between words
        else if (ch == ' ')
        {
            // Put space between two words in a message...equal to seven dots
            // delay(dot_duration * 7);
            vTaskDelay(dot_duration * 7 / portTICK_PERIOD_MS);
        }
        // esp_task_wdt_reset();
    }
}
#endif

long sendTimer = 0;
int btn_count = 0;
int timeHalfSec = 0;

unsigned long timeSec;

char nmea[200];
int nmea_idx = 0;
// NMEA lines pushed to the GNSS terminal (diagnostics)
unsigned long gnssNmeaSent = 0;
// Effective GNSS serial settings, filled in by gnssPrepareUart() and shown in
// the reception diagnostics.
int8_t gnssRxPin = -1;
unsigned long gnssBaudRate = 9600;
char morse[50];
uint8_t morseState = 0;
long int sleep_timer = 0;
bool save_mode = false;
bool save_act = false;
bool manualWiFi = false;
uint8_t heapCount = 0;

// Raised just before the firmware restarts itself. WiFi events and the network
// task stop touching the driver while the shutdown is in progress.
volatile bool systemRebootPending = false;

// Every self-initiated restart goes through here so the reason is visible in
// the log: esp_restart() itself prints nothing at the configured log level, so
// a bare esp_restart() looks like a random reboot.
void systemRestart(const char *reason)
{
    log_e("System restart: %s", reason);
    systemRebootPending = true;
    delay(200); // let the UART drain before the reset
    esp_restart();
}

void msgBox(String msg)
{
#ifdef OLED
    int x = msg.length() * 6;
    int x1 = (SCREEN_WIDTH / 2) - (x / 2);
    int y1 = (SCREEN_HEIGHT / 2);

    display.fillRect(x1 - 7, y1 - 6, x + 14, 28, BLACK);
    display.drawRect(x1 - 5, y1 - 4, x + 10, 24, WHITE);
    display.drawLine(x1 - 3, y1 + 21, x1 + (x + 10) - 4, y1 + 21, WHITE);
    display.drawLine(x1 + (x + 10) - 4, y1 - 2, x1 + (x + 10) - 4, y1 + 21, WHITE);
    display.setCursor(x1, y1 + 5);
    display.print(msg);
    display.display();
#endif
}

// Minimum free stack (in bytes) each task has ever had. ESP-IDF counts task
// stacks in bytes and uxTaskGetStackHighWaterMark() returns bytes as well, so
// a task whose value gets close to 0 is dangerously close to the canary.
// Aim for at least ~25% of STACK_TASK_* still free at the worst moment.
void logTaskStacks()
{
    struct
    {
        const char *name;
        TaskHandle_t handle;
        uint32_t size;
    } tasks[] = {
        {"APRS", taskAPRSHandle, STACK_TASK_APRS},
        {"NET", taskNetworkHandle, STACK_TASK_NETWORK},
        {"SENSOR", taskSensorHandle, STACK_TASK_SENSOR},
        {"POLL", taskAPRSPollHandle, STACK_TASK_APRSPOLL},
        {"GPS", taskGPSHandle, STACK_TASK_GPS},
        {"SERIAL", taskSerialHandle, STACK_TASK_SERIAL},
    };

    char line[224];
#if defined(__XTENSA__)
    const char *arch = "XTENSA";
#else
    const char *arch = "RISC-V";
#endif
    int len = snprintf(line, sizeof(line), "Stack free/total (byte) [%s]:", arch);
    for (size_t i = 0; i < sizeof(tasks) / sizeof(tasks[0]); i++)
    {
        if (tasks[i].handle == NULL || len >= (int)sizeof(line) - 1)
            continue;
        UBaseType_t freeBytes = uxTaskGetStackHighWaterMark(tasks[i].handle);
        len += snprintf(line + len, sizeof(line) - len, " %s=%u/%u", tasks[i].name,
                        (unsigned int)freeBytes, (unsigned int)tasks[i].size);
        if (freeBytes < STACK_TASK_WARN)
            log_e("Stack almost full: %s free %u of %u byte", tasks[i].name,
                  (unsigned int)freeBytes, (unsigned int)tasks[i].size);
    }
    log_d("%s", line);
}

void loop()
{
    const uint32_t maintenanceNowMs = millis();
    if (maintenanceTimer.due(maintenanceNowMs))
    {
        maintenanceTimer.restart(maintenanceNowMs, 10000);
        static MillisTimer stackLogTimer;
        if (stackLogTimer.due(maintenanceNowMs))
        {
            stackLogTimer.restart(maintenanceNowMs, 60000);
            logTaskStacks();
        }
        VbatRead=true;
        VBat_Flag=false;
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
        if (VbatRead)
        {
            VbatRead = false;
            VBat = (double)PMU.getBattVoltage() / 1000;
            VBat_Flag=true;
        }
#elif defined(HELTEC_HTIT_TRACKER)
        if (VbatRead)
        {
            VbatRead = false;
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            digitalWrite(2, HIGH);
            VBat = (double)analogReadMilliVolts(1) / 201.15357F;
            VBat_Flag=true;
        }
#elif defined(HELTEC_V3_GPS)
        if (VbatRead)
        {
            VbatRead = false;
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            digitalWrite(37, HIGH);
            VBat = (double)analogReadMilliVolts(1) / 201.15357F;
            VBat_Flag=true;
        }
#elif defined(APRS_LORA_HT)
        if (VbatRead)
        {
            VbatRead = false;
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            VBat = (double)analogReadMilliVolts(3) / 595.24F;
            VBat_Flag=true;
        }
#elif defined(T_BEAM_S3_1W)
        if (VbatRead)
        {
            VbatRead = false;
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            VBat = (double)analogReadMilliVolts(4) / 333.289F;
            VBat_Flag=true;
        }
#elif defined(BUOY)
        // #ifdef BUOY
        if (VbatRead)
        {
            VbatRead = false;
            analogReadResolution(12);
            analogSetAttenuation(ADC_11db);
            VBat = (double)analogReadMilliVolts(0) * 0.0028F;
            VBat_Flag=true;
        }
        // TempNTC = getTempNTC();

        // if (WiFi.isConnected() || WiFi.softAPgetStationNum()){
        //     sprintf(morse,"B%dT%dS%dW",(int)(VBat*100),(int)(TempNTC*100),gps.satellites.value());
        //     if(WiFi.softAPgetStationNum()) strcat(morse,"A");
        //     if(WiFi.isConnected()) strcat(morse,"S");
        //     //strcat(morse," ");
        // }else{
        //     sprintf(morse," B%dT%dS%d ",(int)(VBat*100),(int)(TempNTC*100),gps.satellites.value());
        // }
        morseState++;
        if (morseState == 1)
        {
            sprintf(morse, "B%d", (int)(VBat * 100));
        }
        else if (morseState == 2)
        {
            sprintf(morse, "T%d", (int)(TempNTC * 100));
        }
        else if (morseState == 3)
        {
            sprintf(morse, "S%d", gps.satellites.value());
        }
        else if (morseState > 5)
        {
            morseState = 0;
        }
        if (morseState > 0 && morseState < 4)
            flash_morse_text(morse, strlen(morse));

        if (VBat < 3.3F)
        {
            PowerOff();
            if (VBat < 3.0F)
            {
                esp_sleep_enable_timer_wakeup(600 * uS_TO_S_FACTOR);
                esp_deep_sleep_start();
            }
        }
#endif
#ifdef APRS_LORA_HT
        // VBat = (double)analogReadMilliVolts(3) / 595.24F;
        // log_d("mV=%.3f",analogReadMilliVolts(3));
#endif
        // float tempCpu;
        //  temp_sensor_start();
        //  delay(1);
        //  temp_sensor_read_celsius(&tempCpu);
        //  temp_sensor_stop();
        log_d("Task process APRS=%iuS\t NETWORK=%iuS\t GPS=%iuS\t SERIAL=%iuS\t \n", timerAPRS, timerNetwork, timerGPS, timerSerial);
        log_d("Free heap: %s KB \tMin Heap: %s KB \tWiFi:%s ,RSSI:%s dBm", String((float)ESP.getFreeHeap() / 1000, 1).c_str(), String((float)ESP.getMinFreeHeap() / 1000, 1).c_str(), String(WiFi.SSID()).c_str(), String(WiFi.RSSI()).c_str());
        // log_d("Free Heap: %s KB \tMin Heap: %s KB \tWiFi:%s ,RSSI:%s dBm ,BAT: %0.3fV ,Temp: %0.2fC", String((float)ESP.getFreeHeap() / 1000, 1).c_str(), String(WiFi.SSID()).c_str(), String(WiFi.RSSI()).c_str(), VBat, TempNTC);

        if ((config.reset_timeout > 0) && (millis() > autoResetTimeout))
        {
            autoResetTimeout = millis() + (config.reset_timeout * 60000);
            log_d("Auto Reset System, free heap %u byte", (unsigned int)ESP.getFreeHeap());
            // Never stop WiFi or suspend the scheduler here: blocking WiFi calls
            // under a suspended scheduler corrupt the task lists and turn a
            // planned restart into a random one.
            systemRestart("auto reset timer");
        }

        // Automatic Restart when heap memory not enough
        #ifdef __XTENSA__
        if (ESP.getFreeHeap() < 60000)
        #else
        if (ESP.getFreeHeap() < 80000)
        #endif
        {
            if (++heapCount >= 3)
            {
                heapCount = 0;
                log_e("Free heap %u byte", (unsigned int)ESP.getFreeHeap());
                systemRestart("low heap");
            }
            else
            {
                log_e("Free heap %u byte (%d/3)", (unsigned int)ESP.getFreeHeap(), heapCount);
            }
        }
        else
        {
            if (heapCount > 0)
                heapCount--;
        }

        if (!((WiFi.isConnected() == true) || (WiFi.softAPgetStationNum() > 0)))
        {
            Sleep_Activate &= ~ACTIVATE_WIFI;
        }

        if ((config.pwr_mode == MODE_B) && config.gnss_enable) // expand sleep delay from GPS moving
        {
            if ((gps.satellites.value() > 3) && (gps.hdop.hdop() < 5) && (gps.speed.kmph() > 10))
            {
                if (config.trk_en)
                {
                    if (config.trk_gps)
                    {
                        if (SB_SPEED > 10)
                            StandByTick = millis() + (config.trk_slowinterval * 1000);
                    }
                    else
                    {
                        StandByTick = millis() + (config.trk_interval * 1000) + 1000;
                        if (save_mode)
                            save_act = true;
                    }
                }
                else if (config.igate_en)
                {
                    if (config.igate_gps)
                    {
                        StandByTick = millis() + (config.igate_interval * 1000) + 1000;
                        if (save_mode)
                            save_act = true;
                    }
                }
                else if (config.digi_en)
                {
                    if (config.digi_gps)
                    {
                        StandByTick = millis() + (config.digi_interval * 1000) + 1000;
                        if (save_mode)
                            save_act = true;
                    }
                }
            }
        }
    }


#ifdef BUOY
    if (gps.location.isValid() && gps.location.isUpdated())
    {
        if (VBat > 4.1F)
            sprintf(morse, "U "); // Bat Full & GPS
        else
            sprintf(morse, "I ");
    }
    else
    {
        if (VBat > 4.1F)
            sprintf(morse, "A "); // Bat Full & NoGPS
        else
            sprintf(morse, "E ");
    }
    flash_morse_text(morse, strlen(morse));
#endif

    vTaskDelay(10 / portTICK_PERIOD_MS);

#ifndef BUOY
#ifdef APRS_LORA_HT
    if (encoder0PosPrev != encoder0Pos)
    {
        if (encoder0Pos > 7)
        {
            encoder0Pos = 0;
        }
        if (encoder0Pos < 0)
        {
            encoder0Pos = 7;
        }
        curTab = (uint8_t)encoder0Pos; // Set current tab
        encoder0PosPrev = encoder0Pos;
        showDisp = true;
        timeSec = timeHalfSec = millis();
    }
#endif
    if (digitalRead(BOOT_PIN) == LOW)
    {
        btn_count++;
        if (btn_count > 200) // Push BOOT >2sec
        {
            btn_count = 0;
            if (curTab == 0)
            {
                showDisp = true;
                timeSec = timeHalfSec = millis();
                if (gps_mode)
                    gps_mode = false;
                else
                    gps_mode = true;
                msgBox("GPS SWAP");
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    delay(100);
                }
            }
            else if (curTab == 4) // System display
            {
                msgBox("POWER OFF");
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    delay(100);
                }
                PowerOff();
                esp_deep_sleep_start();
            }
            else if (curTab == 6) // Wifi display
            {
                if (manualWiFi)
                {
                    manualWiFi = false;
                    msgBox("WiFi OFF");
                    vTaskSuspend(taskNetworkHandle);
                    WiFi.disconnect(true); // Disconnect from the network
                    WiFi.persistent(false);
                    WiFi.mode(WIFI_OFF); // Switch WiFi off
                }
                else
                {
                    manualWiFi = true;
                    msgBox("WiFi ON");
                    vTaskResume(taskNetworkHandle);
                }
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    delay(100);
                }
            }
            else if (curTab == 1) // Status display
            {
                msgBox("MANUAL TX");
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    delay(100);
                }
                EVENT_TX_POSITION = 6;
                tx_interval = config.trk_interval;
            }
        }
        else
        {
        }
    }
    else
    {
        if (btn_count > 0)
        {
            log_d("btn_count=%d", btn_count);
            if (btn_count > 25) // Push BOOT 10sec to Factory Default
            {
                // digitalWrite(LED_RX, LOW);
                // digitalWrite(LED_TX, LOW);
                // defaultConfig();
                // log_d("SYSTEM REBOOT NOW!");
                // esp_restart();
            }
            else
            {
                StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                if (save_mode)
                    save_act = true;
                showDisp = true;
                timeSec = timeHalfSec = millis();
#ifdef ST7735_LED_K_Pin
                ledcWrite(ST7735_LED_K_Pin, (uint32_t)config.disp_brightness);
#endif

#ifndef APRS_LORA_HT
                // if (oledSleepTimeout > 0)
                //{
                curTab++;
                if (curTab > 7)
                    curTab = 0;
                //}
                log_d("curTab=%d", curTab);
#endif
            }
        }
        btn_count = 0;
    }
#endif

#if defined OLED || defined ST7735_160x80
    // Popup Display
    if ((config.oled_enable == true) && (save_mode == false))
    {
        if (dispBuffer && uxQueueMessagesWaiting(dispBuffer) > 0)
        {
            if (millis() > timeHalfSec)
            {
                if (xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(200)) == pdTRUE)
                {
                    DisplayPacket packet;
                    if (xQueueReceive(dispBuffer, &packet, 0) == pdPASS)
                        dispWindow(String(packet.text), 0, false);
                    xSemaphoreGive(i2c0_mutex);
                }
                timeHalfSec = millis() + (config.dispDelay * 1000);
                oledSleepTimeout = millis() + (config.oled_timeout * 1000);
            }
        }
        else
        {
            // if (!getTransmit())
            // {
            if (queTxDisp.getCount() > 0)
            { // have tx info display
                txDisp txs;
                if (queTxDisp.pop(&txs))
                {
                    dispTxWindow(txs);
                    delay(1000);
                    // if (menuSel == 0)
                    //     curTabOld = curTab + 1;
                }
            }
            // }

            // Sleep display
            if (millis() > timeHalfSec)
            {
                if (millis() > timeSec && timeHalfSec > 0)
                {
                    timeSec = millis() + 10000;
                    showDisp = true;
                    // if(curTab<4)
                    //  curTab++;
                    //  if (curTab > 4)
                    //      curTab = 0;
                    //  timeHalfSec = 0;
                    //  oledSleepTimeout = millis() + (config.oled_timeout * 1000);
                }
                else
                {
                    if (config.oled_enable)
                    {
                        if (millis() > oledSleepTimeout && oledSleepTimeout > 0)
                        {
                            showDisp = false;
                            timeHalfSec = 0;
                            oledSleepTimeout = 0;
                            if (xSemaphoreTake(i2c0_mutex, pdMS_TO_TICKS(200)) == pdTRUE)
                            {
#ifdef OLED
                                display.clearDisplay();
                                display.display();
#elif defined(ST7735_160x80)
                                ledcWrite(ST7735_LED_K_Pin, 5);
#endif
                                xSemaphoreGive(i2c0_mutex);
                            }
                        }
                    }
                    else
                    {
                        showDisp = false;
                    }
                }
            }
        }

        if (showDisp)
        {
            showDisp = false;
            timeHalfSec = millis();
            // oledSleepTimeout = millis() + (config.oled_timeout * 1000);
            switch (curTab)
            {
            case 1:
                statisticsDisp();
                timeSec = millis() + 10000;
                break;
            case 2:
                pkgLastDisp();
                timeSec = millis() + 10000;
                break;
            case 3:
                pkgCountDisp();
                timeSec = millis() + 10000;
                break;
            case 4:
                systemDisp();
                timeSec = millis() + 10000;
                break;
            case 5:
                radioDisp();
                timeSec = millis() + 10000;
                break;
            case 6:
                wifiDisp();
                timeSec = millis() + 10000;
                break;
            case 7:
                sensorDisp();
                timeSec = millis() + 10000;
                break;
            case 0:
                gpsDisp();
                timeSec = millis() + 1000;
            }
        }
    }
#endif

        #ifdef SDCARD
        checkSDCard(); // ตรวจสอบการเสียบ/ถอด SD Card อัตโนมัติ
        #endif

    // Tick one secound
    if (millis() > timeSleep)
    {
        // esp_task_wdt_reset();
        timeSleep = millis() + 1000;

        if (config.pwr_en)
        {
            if (config.pwr_mode == MODE_A) // CPU and Radio active, power down control
            {
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                if (PMU.isCharging())
                {
                    StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                }
#endif
                if (((millis() > StandByTick) || (save_act)) && txIdle())
                {
                    save_act = false;
                    if (save_mode == false)
                    {
                        save_mode = true;
                        log_d("System to save mode A %d Sec", config.pwr_sleep_interval);
                        StandByTick = millis() + (config.pwr_sleep_interval * 1000);
                        if (taskSensorHandle)
                            vTaskSuspend(taskSensorHandle);
                        // Power OFF
                        PowerOff();

#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.disableDC5();
                        PMU.disableALDO1(); // QMC6310,BME280,OLED
                        // PMU.disableALDO3(); //LoRa
                        PMU.disableBLDO2();
                        PMU.disableALDO2();
                        // PMU.disableALDO4(); //GNSS,
                        PMU.disableBLDO1(); // TF Card
                        PMU.disableDC3();
#endif
                        setCpuFrequencyMhz(80);
                        // esp_task_wdt_reset();
                        delay(100);
                    }
                    else
                    {
                        // Wakeup
                        save_mode = false;
                        log_d("System to Wakeup save mode A %d Sec", config.pwr_sleep_interval);
                        // sleep_timer = millis() + (config.pwr_sleep_interval * 1000);
                        StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                        // #if defined(__XTENSA__)
                        //                         setCpuFrequencyMhz(240);
                        // #else
                        setCpuFrequencyMhz(160);
                        // #endif
                        PowerOn();
                        sensorInit(false);
                        delay(100);
                        if (taskSensorHandle)
                            vTaskResume(taskSensorHandle);
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.enableDC5();
                        PMU.enableALDO1();
                        PMU.enableALDO3();
                        PMU.enableBLDO2();
                        PMU.enableALDO2();
                        PMU.enableALDO4();
                        PMU.enableBLDO1();
                        PMU.enableDC3();
#endif
                    }
                }
            }
            else if (config.pwr_mode == MODE_B) // Wake up and wait for delay time to sleepp
            {
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                if (PMU.isCharging())
                {
                    StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                }
#endif
                if (((millis() > StandByTick) || (save_act)) && txIdle())
                {
                    save_act = false;
                    if (!save_mode)
                    {
                        if (!aprsClient.stopNetworkTask(taskNetworkHandle))
                        {
                            save_act = true;
                            return;
                        }
                        save_mode = true;
                        log_d("System to light sleep Mode B %d Sec", config.pwr_sleep_interval);
                        // sleep_timer = millis() + (config.pwr_sleep_interval * 1000);
                        StandByTick = millis() + (config.pwr_sleep_interval * 1000);
                        stopSensorTask();
                        PowerOff();
                        // adc_power_off();
                        WiFi.disconnect(true); // Disconnect from the network
                        WiFi.persistent(false);
                        WiFi.mode(WIFI_OFF); // Switch WiFi off

                        // vTaskSuspend(taskNetworkHandle);
                        // delay(100);
                        setCpuFrequencyMhz(80);
// esp_task_wdt_deinit();
#ifdef __XTENSA__
#if SOC_PM_SUPPORT_RTC_SLOW_MEM_PD
                        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON);
#endif
                        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
#endif
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.disableDC5();
                        PMU.disableALDO1(); // QMC6310,BME280,OLED
                        // PMU.disableALDO3(); //LoRa
                        PMU.disableBLDO2();
                        PMU.disableALDO2();
                        PMU.disableALDO4(); // GNSS,
                        PMU.disableBLDO1(); // TF Card
                        PMU.disableDC3();
                        // esp_sleep_enable_ext0_wakeup((gpio_num_t)PMU_IRQ, LOW);
                        gpio_wakeup_enable((gpio_num_t)PMU_IRQ, GPIO_INTR_LOW_LEVEL);
#else
#if defined(__XTENSA__)
                        esp_sleep_enable_ext0_wakeup((gpio_num_t)config.rf_dio1_gpio, HIGH);
                        // gpio_wakeup_enable ((gpio_num_t)config.rf_dio1_gpio, GPIO_INTR_HIGH_LEVEL);
#else
                        // esp_sleep_enable_ext1_wakeup(0x200, ESP_EXT1_WAKEUP_ALL_LOW);
                        esp_deep_sleep_enable_gpio_wakeup((1 << config.rf_dio1_gpio), ESP_GPIO_WAKEUP_GPIO_HIGH);
#endif
#endif

                        delay(100);
#ifdef __XTENSA__
                        esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW);
                        // gpio_wakeup_enable ((gpio_num_t)0, GPIO_INTR_LOW_LEVEL);
#else
                        // esp_deep_sleep_enable_gpio_wakeup((1<<9), ESP_GPIO_WAKEUP_GPIO_LOW);
                        gpio_wakeup_enable((gpio_num_t)9, GPIO_INTR_LOW_LEVEL);
#endif
                        esp_sleep_enable_timer_wakeup((uint64_t)config.pwr_sleep_interval * uS_TO_S_FACTOR);
                        esp_sleep_enable_gpio_wakeup();
                        esp_light_sleep_start();
                        save_mode = true;
                        save_act = true;
                        StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                    }
                    else
                    {
                        // Wakeup
                        save_mode = false;
                        log_d("System to wakeup sleep Mode B %d Sec", config.pwr_sleep_interval);
                        // sleep_timer = millis() + (config.pwr_sleep_interval * 1000);
                        StandByTick = millis() + (config.pwr_stanby_delay * 1000);
#if defined(__XTENSA__)
                        setCpuFrequencyMhz(240);
#else
                        setCpuFrequencyMhz(160);
#endif
                        // esp_task_wdt_reset();
                        //  esp_task_wdt_init(WDT_TIMEOUT, true); // enable panic so ESP32 restarts
                        //  esp_task_wdt_add(NULL);               // add current thread to WDT watch
                        //  esp_task_wdt_reset();
                        //  adc_power_on();
                        //  WiFi.disconnect(false);  // Reconnect the network
                        //  WiFi.mode(WIFI_STA);    // Switch WiFi off
                        PowerOn();
                        sensorInit(false);
                        delay(100);
#ifdef __XTENSA__
                        xTaskCreatePinnedToCore(
                            taskNetwork,        /* Function to implement the task */
                            "taskNetwork",      /* Name of the task */
                            STACK_TASK_NETWORK, /* Stack size in byte (ESP-IDF) */
                            NULL,               /* Task input parameter */
                            0,                  /* Priority of the task */
                            &taskNetworkHandle, /* Task handle. */
                            1);                 /* Core where the task should run */
#else
                        xTaskCreatePinnedToCore(
                            taskNetwork,        /* Function to implement the task */
                            "taskNetwork",      /* Name of the task */
                            STACK_TASK_NETWORK, /* Stack size in byte (ESP-IDF) */
                            NULL,               /* Task input parameter */
                            1,                  /* Priority of the task */
                            &taskNetworkHandle, /* Task handle. */
                            0);                 /* Core where the task should run */
#endif
                        startSensorTask();
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                        PMU.enableDC5();
                        PMU.enableALDO1();
                        PMU.enableALDO3();
                        PMU.enableBLDO2();
                        PMU.enableALDO2();
                        PMU.enableALDO4();
                        PMU.enableBLDO1();
                        PMU.enableDC3();
#endif
                    }
                }
            }
            else if (config.pwr_mode == MODE_C) // Wake up and wait for event to sleep
            {
                if ((Sleep_Activate == ACTIVATE_OFF) && (millis() > StandByTick) && txIdle())
                {
                    log_d("System to SLEEP Mode %d Sec", config.pwr_sleep_interval);
                    // radioSleep();
                    // esp_deep_sleep_enable_gpio_wakeup(BIT(DEFAULT_WAKEUP_PIN), DEFAULT_WAKEUP_LEVEL));
                    PowerOff();
                    // delay(100);
                    // esp_sleep_enable_ext0_wakeup(GPIO_NUM_14,LOW);
                    radioSleep();
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
                    PMU.disableDC5();
                    PMU.disableALDO1();
                    PMU.disableALDO3();
                    PMU.disableBLDO2();
                    PMU.disableALDO2();
                    PMU.disableALDO4();
                    PMU.disableBLDO1();
                    PMU.disableDC3();
#endif

                    delay(100);
#ifdef __XTENSA__
                    esp_sleep_enable_ext1_wakeup(0x1, ESP_EXT1_WAKEUP_ALL_LOW);
#else
                    esp_deep_sleep_enable_gpio_wakeup((1 << 9), ESP_GPIO_WAKEUP_GPIO_LOW);
#endif
                    esp_sleep_enable_timer_wakeup((uint64_t)config.pwr_sleep_interval * uS_TO_S_FACTOR);
                    esp_deep_sleep_start();
                }
            }
        }
        // if (ESP.getFreeHeap() < 60000)
        //     esp_restart();
        // Serial.println(String(ESP.getFreeHeap()));
    }
}

String sendIsAckMsg(String toCallSign, int msgId)
{
    char str[250];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    snprintf(call, sizeof(call), "%s-%d", config.igate_mycall, config.igate_ssid);
    // APRS addressee field is 9 characters, never copy an unbounded callsign
    strlcpy(&call[0], toCallSign.c_str(), 10);
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;
    memset(&str[0], 0, 250);

    snprintf(str, sizeof(str), "%s-%d>APE32L%s::%s:ack%d", config.igate_mycall, config.igate_ssid, VERSION, call, msgId);
    //	client.println(str);
    return String(str);
}

void sendIsPkg(char *raw)
{
    char str[300];
    snprintf(str, sizeof(str), "%s-%d>APE32L%s:%s", config.igate_mycall, config.igate_ssid, VERSION, raw);
    // client.println(str);
    aprsClient.writeLine(str);
    if (config.digi_en)
        pkgTxPush(str, strlen(str), 0, RF_CHANNEL);
}

void sendIsPkgMsg(char *raw)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (config.igate_ssid == 0)
        snprintf(call, sizeof(call), "%s", config.igate_mycall);
    else
        snprintf(call, sizeof(call), "%s-%d", config.igate_mycall, config.igate_ssid);
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.igate_ssid == 0)
        snprintf(str, sizeof(str), "%s>APE32L::%s:%s", config.igate_mycall, call, raw);
    else
        snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s", config.igate_mycall, config.igate_ssid, call, raw);

    aprsClient.writeLine(str);
    // if (config.tnc && config.tnc_digi)
    //     pkgTxUpdate(str, 0);
    // APRS_sendTNC2Pkt(tnc2Raw); // Send packet to RF
}

void sendTelemetry_0(char *raw, bool header)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (config.tlm0_ssid == 0)
        snprintf(call, sizeof(call), "%s", config.tlm0_mycall);
    else
        snprintf(call, sizeof(call), "%s-%d", config.tlm0_mycall, config.tlm0_ssid);

    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (header)
    {
        if (config.tlm0_ssid == 0)
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.tlm0_mycall, config.tlm0_path, call, raw);
                else
                    snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.tlm0_mycall, call, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.tlm0_mycall, getPath(config.tlm0_path).c_str(), call, raw);
            }
        }
        else
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path, call, raw);
                else
                    snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.tlm0_mycall, config.tlm0_ssid, call, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.tlm0_mycall, config.tlm0_ssid, getPath(config.tlm0_path).c_str(), call, raw);
            }
        }
    }
    else
    {
        if (config.tlm0_ssid == 0)
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s>APE32L-%d:%s", config.tlm0_mycall, config.tlm0_path, raw);
                else
                    snprintf(str, sizeof(str), "%s>APE32L:%s", config.tlm0_mycall, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s>APE32L,%s:%s", config.tlm0_mycall, getPath(config.tlm0_path).c_str(), raw);
            }
        }
        else
        {
            if (config.tlm0_path < 5)
            {
                if (config.tlm0_path > 0)
                    snprintf(str, sizeof(str), "%s-%d>APE32L-%d:%s", config.tlm0_mycall, config.tlm0_ssid, config.tlm0_path, raw);
                else
                    snprintf(str, sizeof(str), "%s-%d>APE32L:%s", config.tlm0_mycall, config.tlm0_ssid, raw);
            }
            else
            {
                snprintf(str, sizeof(str), "%s-%d>APE32L,%s:%s", config.tlm0_mycall, config.tlm0_ssid, getPath(config.tlm0_path).c_str(), raw);
            }
        }
    }

    uint8_t SendMode = 0;
    if (config.tlm0_2rf)
        SendMode |= RF_CHANNEL;
    if (config.tlm0_2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.tlm0_2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), 0, SendMode);

#if 1
    if (config.tlm0_2rf)
    { // TLM SEND TO RF
        SendMode |= RF_CHANNEL;
        // char *rawP = (char *)malloc(rawData.length());
        //  rawData.toCharArray(rawP, rawData.length());
        // memcpy(rawP, rawData.c_str(), rawData.length());
        pkgTxPush(str, strlen(str), 0, RF_CHANNEL);
        // pushTxDisp(TXCH_RF, "TX DIGI POS", sts);
        // free(rawP);
    }
    if (config.tlm0_2inet)
        aprsClient.writeLine(str);
#endif
}

void sendTelemetry_trk(char *raw, int dly_ms)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (strlen(config.trk_item) > 3)
    {
        snprintf(call, sizeof(call), "%s", config.trk_item);
    }
    else
    {
        if (config.trk_ssid == 0)
            snprintf(call, sizeof(call), "%s", config.trk_mycall);
        else
            snprintf(call, sizeof(call), "%s-%d", config.trk_mycall, config.trk_ssid);
    }
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.trk_ssid == 0)
    {
        if (config.trk_path < 5)
        {
            if (config.trk_path > 0)
                snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.trk_mycall, config.trk_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.trk_mycall, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.trk_mycall, getPath(config.trk_path).c_str(), call, raw);
        }
    }
    else
    {
        if (config.trk_path < 5)
        {
            if (config.trk_path > 0)
                snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.trk_mycall, config.trk_ssid, config.trk_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.trk_mycall, config.trk_ssid, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.trk_mycall, config.trk_ssid, getPath(config.trk_path).c_str(), call, raw);
        }
    }

    uint8_t SendMode = 0;
    if (config.trk_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.trk_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.trk_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), dly_ms, SendMode);

    // if (config.trk_loc2rf)
    // { // TLM SEND TO RF
    //     pkgTxPush(str, strlen(str), 0);
    // }
    // if (config.trk_loc2inet)
    // { // TLM SEND TO APRS-IS
    //     if (aprsClient.connected())
    //     {
    //         status.txCount++;
    //         aprsClient.printf("%s\r\n", str); // Send packet to Inet
    //         delay(2000);
    //     }
    // }
}

void sendTelemetry_igate(char *raw, int dly_ms)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);
    if (strlen(config.igate_object) > 3)
    {
        snprintf(call, sizeof(call), "%s", config.igate_object);
    }
    else
    {
        if (config.igate_ssid == 0)
            snprintf(call, sizeof(call), "%s", config.igate_mycall);
        else
            snprintf(call, sizeof(call), "%s-%d", config.igate_mycall, config.igate_ssid);
    }
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.igate_ssid == 0)
    {
        if (config.igate_path < 5)
        {
            if (config.igate_path > 0)
                snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.igate_mycall, config.igate_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.igate_mycall, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.igate_mycall, getPath(config.igate_path).c_str(), call, raw);
        }
    }
    else
    {
        if (config.igate_path < 5)
        {
            if (config.igate_path > 0)
                snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.igate_mycall, config.igate_ssid, config.igate_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.igate_mycall, config.igate_ssid, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.igate_mycall, config.igate_ssid, getPath(config.igate_path).c_str(), call, raw);
        }
    }

    uint8_t SendMode = 0;
    if (config.igate_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.igate_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.igate_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), dly_ms, SendMode);
    // if (config.igate_loc2rf)
    // { // TLM SEND TO RF
    //     pkgTxPush(str, strlen(str), 0);
    // }
    // if (config.igate_loc2inet)
    // { // TLM SEND TO APRS-IS
    //     if (aprsClient.connected())
    //     {
    //         status.txCount++;
    //         aprsClient.printf("%s\r\n", str); // Send packet to Inet
    //         delay(2000);
    //     }
    // }
}

void sendTelemetry_digi(char *raw, int dly_ms)
{
    char str[300];
    char call[11];
    int i;
    memset(&call[0], 0, 11);

    if (config.digi_ssid == 0)
        snprintf(call, sizeof(call), "%s", config.digi_mycall);
    else
        snprintf(call, sizeof(call), "%s-%d", config.digi_mycall, config.digi_ssid);
    i = strlen(call);
    for (; i < 9; i++)
        call[i] = 0x20;

    if (config.digi_ssid == 0)
    {
        if (config.digi_path < 5)
        {
            if (config.digi_path > 0)
                snprintf(str, sizeof(str), "%s>APE32L-%d::%s:%s ", config.digi_mycall, config.digi_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s>APE32L::%s:%s ", config.digi_mycall, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s>APE32L,%s::%s:%s ", config.digi_mycall, getPath(config.digi_path).c_str(), call, raw);
        }
    }
    else
    {
        if (config.digi_path < 5)
        {
            if (config.digi_path > 0)
                snprintf(str, sizeof(str), "%s-%d>APE32L-%d::%s:%s ", config.digi_mycall, config.digi_ssid, config.digi_path, call, raw);
            else
                snprintf(str, sizeof(str), "%s-%d>APE32L::%s:%s ", config.digi_mycall, config.digi_ssid, call, raw);
        }
        else
        {
            snprintf(str, sizeof(str), "%s-%d>APE32L,%s::%s:%s ", config.digi_mycall, config.digi_ssid, getPath(config.digi_path).c_str(), call, raw);
        }
    }

    uint8_t SendMode = 0;
    if (config.digi_loc2rf)
        SendMode |= RF_CHANNEL;
    if (config.digi_loc2inet)
        SendMode |= INET_CHANNEL;
#ifdef RF2
    if (config.digi_loc2rf2)
        SendMode |= RF2_CHANNEL;
#endif
    pkgTxPush(str, strlen(str), dly_ms, SendMode);
    // if (config.digi_loc2rf)
    // { // TLM SEND TO RF
    //     pkgTxPush(str, strlen(str), 0);
    // }
    // if (config.digi_loc2inet)
    // { // TLM SEND TO APRS-IS
    //     if (aprsClient.connected())
    //     {
    //         status.txCount++;
    //         aprsClient.printf("%s\r\n", str); // Send packet to Inet
    //         delay(2000);
    //     }
    // }
}

RTC_DATA_ATTR statusType statOld;
#ifdef PPPOS
extern pppType pppStatus; // defined below, but needed by the GSM RSSI channel
#endif
uint8_t getState(int ch)
{
    int val = 0;
    switch (ch)
    {
    case 0: // none
        val = 0;
        break;
    case 1: // allCount
        val = status.allCount - statOld.allCount;
        statOld.allCount = status.allCount;
        break;
    case 2: // rf2inet
        val = status.rf2inet - statOld.rf2inet;
        statOld.rf2inet = status.rf2inet;
        break;
    case 3: // inet2rf
        val = status.inet2rf - statOld.inet2rf;
        statOld.inet2rf = status.inet2rf;
        break;
    case 4: // digi
        val = status.digiCount - statOld.digiCount;
        statOld.digiCount = status.digiCount;
        break;
    case 5: // Drop
        val = status.dropCount - statOld.dropCount;
        statOld.dropCount = status.dropCount;
        break;
    case 6: // free internal RAM, KB
        val = ESP.getFreeHeap() / 1024;
        break;
    case 7: // battery voltage x10 (4.12V -> 41, use EQNS b=0.1)
        val = (int)(VBat * 10.0f);
        break;
    case 8: // CPU temperature, degree C
        val = (int)temperatureRead();
        break;
    case 9: // WiFi RSSI, positive magnitude (-67dBm -> 67, use EQNS b=-1)
        val = WiFi.isConnected() ? -(int)WiFi.RSSI() : 0;
        break;
#ifdef PPPOS
    case 10: // GSM/PPP RSSI, positive magnitude (-127 means unknown)
        val = (pppStatus.rssi <= -127 || pppStatus.rssi >= 0) ? 0 : -pppStatus.rssi;
        break;
#endif
    }
    if (val < 0)
        val = 0;
    else if (val > 255)
        val = 255;
    return val;
}

bool getBits(int ch)
{
    bool val = false;
    switch (ch)
    {
    case 0: // none
        val = 0;
        break;
    case 1: // IGATE Enable
        val = config.igate_en;
        break;
    case 2: // DIGI Enable
        val = config.digi_en;
        break;
    case 3: // WX Enable
        val = config.wx_en;
        break;
    case 4: // Sat Enable
        val = 0;
        break;
    case 5: // APRS-IS Status
        if (aprsClient.receiving())
            val = 1;
        break;
    case 6: // VPN Status
        val = wireguard_active();
        break;
    case 7: // 4G LTE
#ifdef PPPOS
        if (PPP.connected())
            val = 1;
        else
#endif
            val = 0;
        break;
    case 8: // MQTT
#if defined(MQTT)
        if (clientMQTT.connected())
            val = 1;
        else
            val = 0;
        break;
#else
        val = 0;
#endif
        break;
    }
    return val;
}

void getTelemetry_0()
{
    systemTLM.A1 = getState(config.tml0_data_channel[0]);
    systemTLM.A2 = getState(config.tml0_data_channel[1]);
    systemTLM.A3 = getState(config.tml0_data_channel[2]);
    systemTLM.A4 = getState(config.tml0_data_channel[3]);
    systemTLM.A5 = getState(config.tml0_data_channel[4]);
    systemTLM.BITS = 0;
    if (getBits(config.tml0_data_channel[5]))
        systemTLM.BITS |= 0x01;
    if (getBits(config.tml0_data_channel[6]))
        systemTLM.BITS |= 0x02;
    if (getBits(config.tml0_data_channel[7]))
        systemTLM.BITS |= 0x04;
    if (getBits(config.tml0_data_channel[8]))
        systemTLM.BITS |= 0x08;
    if (getBits(config.tml0_data_channel[9]))
        systemTLM.BITS |= 0x10;
    if (getBits(config.tml0_data_channel[10]))
        systemTLM.BITS |= 0x20;
    if (getBits(config.tml0_data_channel[11]))
        systemTLM.BITS |= 0x40;
    if (getBits(config.tml0_data_channel[12]))
        systemTLM.BITS |= 0x80;
}

String getPath(int idx)
{
    String ret = "";
    switch (idx)
    {
    case 0: // OFF
        ret = "";
        break;
    case 1: // DST-TRACE1
    case 2: // DST-TRACE2
    case 3: // DST-TRACE3
    case 4: // DST-TRACE4
        ret = "DST" + String(idx);
        break;
    case 5: // TRACE1-1
        ret = "TRACE1-1";
        break;
    case 6:
        ret = "TRACE2-2";
        break;
    case 7:
        ret = "TRACE3-3";
        break;
    case 8:
        ret = "WIDE1-1";
        break;
    case 9:
        ret = "RFONLY";
        break;
    case 10:
        ret = "RELAY";
        break;
    case 11:
        ret = "GATE";
        break;
    case 12:
        ret = "ECHO";
        break;
    case 13: // UserDefine1
        ret = String(config.path[0]);
        break;
    case 14: // UserDefine2
        ret = String(config.path[1]);
        break;
    case 15: // UserDefine3
        ret = String(config.path[2]);
        break;
    case 16: // UserDefine4
        ret = String(config.path[3]);
        break;
    default:
        ret = "WIDE1-1";
        break;
    }
    return ret;
}

void GPS_INIT()
{
    // SerialGPS.begin(config.gnss_baudrate, SERIAL_8N1, config.gnss_rx_gpio, config.gnss_tx_gpio);
    //  SerialGPS.begin(config.gnss_baudrate, EspSoftwareSerial::SWSERIAL_8N1, config.gnss_rx_gpio, config.gnss_tx_gpio);
    // SerialGPS.flush();
    //  while (SerialGPS.available() > 0)
    //      SerialGPS.read();
}

WiFiClient gnssClient;
// WiFiClient tncClient;
extern AsyncWebSocket ws_gnss;
unsigned long gnssTimeInterval = 0;

// void taskGPSActive()
// {
//     int c;
//     // log_d("GNSS Init");
//     nmea_idx = 0;

//     // if (config.gnss_enable)
//     // {
//     //     if ((config.gnss_channel > 0) && (config.gnss_channel < 4))
//     //     {
//     //         if (strstr("AT", config.gnss_at_command) >= 0)
//     //         {
//     //             if (config.gnss_channel == 1)
//     //             {
//     //                 Serial.println(config.gnss_at_command);
//     //             }
//     //             else if (config.gnss_channel == 2)
//     //             {
//     //                 Serial1.println(config.gnss_at_command);
//     //             }
//     //             else if (config.gnss_channel == 3)
//     //             {
//     //                 Serial2.println(config.gnss_at_command);
//     //             }
//     //         }
//     //     }
//     // }
//     // for (;;)
//     {
//         if (config.gnss_enable)
//         {
//             if ((config.gnss_channel > 0) && (config.gnss_channel < 4))
//             {
//                 do
//                 {
//                     c = -1;
//                     if (config.gnss_channel == 1)
//                     {
//                         c = Serial.read();
//                     }
//                     else if (config.gnss_channel == 2)
//                     {
//                         c = Serial1.read();
//                     }

//                     if (c > -1)
//                     {
//                         gps.encode((char)c);
//                         if (webServiceBegin == false)
//                         {
//                             if (nmea_idx > 399)
//                             {
//                                 nmea_idx = 0;
//                                 memset(nmea, 0, sizeof(nmea));
//                                 // SerialGNSS->flush();
//                             }
//                             else
//                             {
//                                 nmea[nmea_idx++] = (char)c;
//                                 if ((char)c == 0x0A || (char)c == 0x0D)
//                                 {
//                                     // nmea[nmea_idx] = 0;
//                                     if (nmea_idx > 10)
//                                     {
//                                         if (ws_gnss.enabled() && !ws_gnss.getClients().isEmpty())
//                                         {
//                                             handle_ws_gnss(nmea, nmea_idx);
//                                         }
//                                         log_d("[%d]:%s", nmea_idx, nmea);

//                                         nmea_idx = 0;
//                                         memset(nmea, 0, sizeof(nmea));
//                                     }
//                                     break;
//                                 }
//                             }
//                         }
//                         //}
//                     }
//                     else
//                     {
//                         break;
//                     }
//                 } while (1);
//             }
//             else if (config.gnss_channel == 4)
//             { // TCP
//                 if (WiFi.isConnected())
//                 {
//                     if (!gnssClient.connected())
//                     {
//                         gnssClient.connect(config.gnss_tcp_host, config.gnss_tcp_port);
//                         log_d("GNSS TCP ReConnect to %s:%d", config.gnss_tcp_host, config.gnss_tcp_port);
//                         delay(3000);
//                     }
//                     else
//                     {
//                         while (gnssClient.available())
//                         {
//                             c = (char)gnssClient.read();
//                             // Serial.print(c);
//                             gps.encode(c);
//                             if (webServiceBegin == false)
//                             {
//                                 if (nmea_idx > 195)
//                                 {
//                                     nmea_idx = 0;
//                                     memset(nmea, 0, sizeof(nmea));
//                                 }
//                                 else
//                                 {
//                                     nmea[nmea_idx++] = c;
//                                     if (c == '\r' || c == '\n')
//                                     {
//                                         nmea[nmea_idx] = 0;
//                                         if (nmea_idx > 5)
//                                         {
//                                             if (ws_gnss.enabled() && !ws_gnss.getClients().isEmpty())
//                                             {
//                                                 handle_ws_gnss(nmea, nmea_idx);
//                                             }
//                                             // log_d("%s",nmea);
//                                         }
//                                         nmea_idx = 0;
//                                     }
//                                 }
//                             }
//                         }
//                     }
//                 }
//             }

//             if (firstGpsTime && gps.time.isValid())
//             {
//                 if (gps.time.isUpdated())
//                 {
//                     time_t timeGps = getGpsTime(); // Local gps time
//                     if (timeGps > 1700000000 && timeGps < 2347462800)
//                     {
//                         setTime(timeGps);
//                         time_t rtc = timeGps;
//                         timeval tv = {rtc, 0};
//                         timezone tz = {TZ_SEC + DST_MN, 0};
//                         settimeofday(&tv, &tz);
// #ifdef DEBUG
//                         log_d("\nSET GPS Timestamp = %u Year=%d\n", timeGps, year());
// #endif
//                         // firstGpsTime = false;
//                         firstGpsTime = false;
//                         if (startTime == 0)
//                             startTime = now();
//                     }
//                     else
//                     {
//                         startTime = 0;
//                     }
//                 }
//             }
//         }
//     }
// }

#include "gnss/gnss_task.inc"

void taskSerial(void *pvParameters)
{
    String raw;
    int c;
    char rawP[300];
    char call[11];
    log_d("Serial task Init");
    nmea_idx = 0;
    if (config.ext_tnc_enable)
    {
        if (config.ext_tnc_channel == 1)
        {

#if ARDUINO_USB_MODE
            Serial.setTimeout(10);
#endif
        }
        else if (config.ext_tnc_channel == 2)
        {
            Serial1.setTimeout(10);
        }
        else if (config.ext_tnc_channel == 3)
        {
            // Serial2.setTimeout(10);
        }
    }
    if (config.wx_en)
    {
        //         if (config.wx_channel == 1)
        //         {
        // #if ARDUINO_USB_CDC_ON_BOOT
        //             Serial0.setTimeout(10);
        // #else
        //             Serial.setTimeout(10);
        // #endif
        //         }
        //         else if (config.wx_channel == 2)
        //         {
        //             Serial1.setTimeout(10);
        //         }
        //         else if (config.wx_channel == 3)
        //         {
        //             // Serial2.setTimeout(10);
        //         }
    }
    for (;;)
    {
        timerSerial = millis() - timerSerial_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerSerial_old = micros();

        if (config.wx_en)
        {
            //             if (config.wx_channel > 0 && config.wx_channel < 4)
            //             {
            //                 String wx = "";
            //                 if (config.wx_channel == 1)
            //                 {
            // #if ARDUINO_USB_CDC_ON_BOOT
            //                     wx = Serial.readString();
            // #else
            //                     wx = Serial.readString();
            // #endif
            //                 }
            //                 else if (config.wx_channel == 2)
            //                 {
            //                     wx = Serial1.readString();
            //                 }
            //                 else if (config.wx_channel == 3)
            //                 {
            //                     // wx = Serial2.readString();
            //                 }
            //                 // if (wx!="")
            //                 //{
            //                 // while (SerialWX->available())
            //                 //{
            //                 // String wx = SerialWX->readString();
            //                 if (wx != "" && wx.indexOf("DATA:") >= 0)
            //                 {
            //                     log_d("WX Raw >> %d", wx.c_str());
            //                     getCSV2Wx(wx);
            //                 }
            //                 //}
            //                 //}
            //             }
            // else if(config.wx_channel == 4){
            //     bool result=getM702Modbus(modbus);
            // }
        }

        if (config.ext_tnc_enable && (config.ext_tnc_mode > 0 && config.ext_tnc_mode < 5))
        {
            if (config.ext_tnc_mode == 1)
            { // KISS
                // KISS MODE
                do
                {
                    c = -1;
                    if (config.ext_tnc_channel == 1)
                    {
                        if (Serial0.available())
                            c = Serial0.read();
                    }
                    else if (config.ext_tnc_channel == 2)
                    {
                        if (Serial1.available())
                            c = Serial1.read();
                    }
#if SOC_UART_NUM > 2
                    else if (config.ext_tnc_channel == 3)
                    {
                        if (Serial2.available())
                            c = Serial2.read();
                    }
#endif
                    else if (config.ext_tnc_channel == 4)
                    {
                        if (Serial.available())
                            c = Serial.read();
                    }

                    if (c > -1)
                        kiss_serial((uint8_t)c);
                    else
                        break;
                } while (c > -1);
            }
            else if (config.ext_tnc_mode == 2)
            { // TNC2RAW
                raw.clear();
                if (config.ext_tnc_channel == 1)
                {
                    if (Serial0.available())
                        raw = Serial0.readStringUntil(0x0D);
                }
                else if (config.ext_tnc_channel == 2)
                {
                    if (Serial1.available())
                        raw = Serial1.readStringUntil(0x0D);
                }
#if SOC_UART_NUM > 2
                else if (config.ext_tnc_channel == 3)
                {
                    if (Serial2.available())
                        raw = Serial2.readStringUntil(0x0D);
                }
#endif
                else if (config.ext_tnc_channel == 4)
                {
                    if (Serial.available())
                        raw = Serial.readStringUntil(0x0D);
                }

                log_d("Ext TNC2RAW RX:%s", raw.c_str());
                String src_call = raw.substring(0, raw.indexOf('>'));
                if ((src_call != "") && (src_call.length() < 10) && (raw.length() < sizeof(rawP)))
                {
                    memset(call, 0, sizeof(call));
                    strcpy(call, src_call.c_str());
                    strcpy(rawP, raw.c_str());
                    uint16_t type = pkgType((const char *)rawP);
                    pkgListUpdate(call, rawP, type, 1);
                    if (config.rf2inet && aprsClient.writeLine(rawP))
                    {
                        status.rf2inet++;
                        // igateTLM.RF2INET++;
                        // igateTLM.RX++;
                    }
                }
            }
            else if (config.ext_tnc_mode == 3)
            { // YAESU FTM-350,FTM-400
                String info = "";
                if (config.ext_tnc_channel == 1)
                {
                    if (Serial0.available())
                        info = Serial0.readStringUntil(0x0D);
                }
                else if (config.ext_tnc_channel == 2)
                {
                    if (Serial1.available())
                        info = Serial1.readStringUntil(0x0D);
                }
#if SOC_UART_NUM > 2
                else if (config.ext_tnc_channel == 3)
                {
                    if (Serial2.available())
                        info = Serial2.readStringUntil(0x0D);
                }
#endif
                else if (config.ext_tnc_channel == 4)
                {
                    if (Serial.available())
                        info = Serial.readStringUntil(0x0D);
                }

                //  log_d("Ext Yaesu Packet >> %s",info.c_str());
                int ed = info.indexOf(" [");
                if (info != "" && ed > 10)
                {
                    raw.clear();
                    raw = info.substring(0, ed);
                    int st = info.indexOf(">:");
                    if (st > ed)
                    {
                        int idx = 0;
                        st += 2;
                        for (int i = 0; i < 5; i++)
                        {
                            if (info.charAt(st + i) == 0x0A || info.charAt(st + i) == 0x0D)
                            {
                                idx++;
                            }
                            else
                            {
                                break;
                            }
                        }
                        st += idx;
                        ed = info.indexOf(0x0D, st + 1);
                        if (ed > info.length())
                            ed = info.length();
                        if (ed > st)
                        {
                            raw += ":" + info.substring(st, ed);

                            String src_call = raw.substring(0, raw.indexOf('>'));
                            if ((src_call != "") && (src_call.length() < 11) && (raw.length() < sizeof(rawP)))
                            {
                                memset(call, 0, sizeof(call));
                                strcpy(call, src_call.c_str());
                                memset(rawP, 0, sizeof(rawP));
                                strcpy(rawP, raw.c_str());
                                log_d("Yaesu Packet: CallSign:%s RAW:%s", call, rawP);
                                // String hstr="";
                                // for(int i=0;i<raw.length();i++){
                                //     hstr+=" "+String(rawP[i],HEX);
                                // }
                                // log_d("HEX: %s",hstr.c_str());
                                uint16_t type = pkgType((const char *)rawP);
                                pkgListUpdate(call, rawP, type, 1);
                                if (config.rf2inet && aprsClient.writeLine(rawP))
                                {
                                    status.rf2inet++;
                                    // igateTLM.RF2INET++;
                                    // igateTLM.RX++;
                                }
                            }
                        }
                    }
                }
            }
            //}
        }

        if (config.at_cmd_uart > 0)
        {
            if (config.at_cmd_uart == 1)
            { // UART0
                if (Serial0.available())
                {
                    String cmd = Serial0.readStringUntil('\n');
                    cmd.trim();
                    String ret = handleATCommand(String((char *)cmd.c_str()));
                    if (ret != "")
                        Serial0.println(ret);
                    log_d("AT-Command response: %s", ret.c_str());
                }
            }
            else if (config.at_cmd_uart == 2)
            { // UART1
                if (Serial1.available())
                {
                    String cmd = Serial1.readStringUntil('\n');
                    cmd.trim();
                    String ret = handleATCommand(String((char *)cmd.c_str()));
                    if (ret != "")
                        Serial1.println(ret);
                    log_d("AT-Command response: %s", ret.c_str());
                }
            }
#if SOC_UART_NUM > 2
            else if (config.at_cmd_uart == 3)
            { // UART2
                if (Serial2.available())
                {
                    String cmd = Serial2.readStringUntil('\n');
                    cmd.trim();
                    String ret = handleATCommand(String((char *)cmd.c_str()));
                    if (ret != "")
                        Serial2.println(ret);
                    log_d("AT-Command response: %s", ret.c_str());
                }
            }
#endif
            else if (config.at_cmd_uart == 4)
            { // USB-CDC
                if (Serial.available())
                {
                    String cmd = Serial.readStringUntil('\n');
                    cmd.trim();
                    String ret = handleATCommand(String((char *)cmd.c_str()));
                    if (ret != "")
                        Serial.println(ret);
                    log_d("AT-Command response: %s", ret.c_str());
                }
            }
        }
    }
}

uint32_t timeSlot;
unsigned long iGatetickInterval;
unsigned long WxInterval;
unsigned long WxIntervalAvg = 0;
unsigned long msgInterval;
bool initInterval = true;
int trkTlmInvCount = 0;
int igateTlmInvCount = 0;
int digiTlmInvCount = 0;

void taskAPRS(void *pvParameters)
{
    char sts[50];
    unsigned long tickInterval = 0;
    unsigned long DiGiInterval = 0;

    unsigned long igateSTSInterval = 0;
    unsigned long digiSTSInterval = 0;
    unsigned long trkSTSInterval = 0;

    log_d("Task APRS has been start");

#ifdef T_BEAM_S3_BPF
    pinMode(16, OUTPUT);
    digitalWrite(16, HIGH);
#endif
    APRS_init(&config);
#ifdef RF2
    APRS_init2(&config);
#endif
    // APRS_setCallsign(config.igate_mycall, config.igate_ssid);
    sendTimer = millis() - (config.igate_interval * 1000) + 30000;
    // igateTLM.TeleTimeout = millis() + 60000; // 1Min

    timeAprs = 0;
    timeSlot = millis();

    msgInterval = millis() + 30000;

    tx_interval = config.trk_interval;
    initInterval = true;
    AFSKInitAct = true;
    WxIntervalAvg = millis() + (600 * 1000);
    WxInterval = millis() + (config.wx_interval * 1000);
    log_d("Task APRS init susses....");
    for (;;)
    {
        long now = millis();
        // wdtSensorTimer = now;
        time_t timeStamp;
        time(&timeStamp);
        if (initInterval)
        {
            tickInterval = DiGiInterval = iGatetickInterval = millis() + 10000;
            igateSTSInterval = digiSTSInterval = trkSTSInterval = millis() + 15000;
            systemTLM.ParmTimeout = millis() + 20000;
            systemTLM.TeleTimeout = millis() + 30000;
            initInterval = false;
            // tx_interval = config.trk_interval;
            //  if (config.pwr_en)
            //  {
            //      if (config.pwr_mode == MODE_A || config.pwr_mode == MODE_B) // CPU and Radio active, power down control
            //      {
            //              tx_interval = config.pwr_stanby_delay;
            //              tx_counter = 10;
            //      }
            //  }else{
            tx_counter = tx_interval - 10;
            //}
        }
        timerAPRS = micros() - timerAPRS_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerAPRS_old = micros();

        if (now > msgInterval)
        {
            msgInterval = millis() + config.msg_interval;
            sendAPRSMessageRetry();
        }

#ifdef BLUETOOTH
#if !defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32C6)
        if (NuSerial.isConnected())
        {
            if (NuSerial.available())
            {
                log_d("Bluetooth RX Data: %d Byte", NuSerial.available());
                if (config.bt_mode == 1)
                { // TNC2RAW MODE
                    String rxValue = NuSerial.readString();
                    uint8_t SendMode = 0;
                    if (config.igate_loc2rf)
                        SendMode |= RF_CHANNEL;
                    if (config.igate_loc2inet)
                        SendMode |= INET_CHANNEL;
#ifdef RF2
                    if (config.igate_loc2rf2)
                        SendMode |= RF2_CHANNEL;
#endif
                    pkgTxPush(rxValue.c_str(), rxValue.length(), 1, SendMode);
                }
                else if (config.bt_mode == 2)
                {
                    // KISS MODE
                    size_t num = NuSerial.available();
                    for (int i = 0; i < num; i++)
                    {
                        kiss_serial((uint8_t)NuSerial.read());
                    }
                }
                else if (config.bt_mode == 3)
                { // AT COMMAND
                    String cmd = NuSerial.readStringUntil('\n');
                    cmd.trim();
                    String ret = handleATCommand(String((char *)cmd.c_str()));
                    if (ret != "")
                        NuSerial.println(ret);
                    log_d("AT-Command response: %s", ret.c_str());
                }
            }
        }
#else
        if (SerialBT.available())
        {
            log_d("Bluetooth RX Data: %d Byte", SerialBT.available());
            if (config.bt_mode == 1)
            { // TNC2RAW MODE
                String rxValue = SerialBT.readString();
                uint8_t SendMode = 0;
                if (config.igate_loc2rf)
                    SendMode |= RF_CHANNEL;
                if (config.igate_loc2inet)
                    SendMode |= INET_CHANNEL;
#ifdef RF2
                if (config.igate_loc2rf2)
                    SendMode |= RF2_CHANNEL;
#endif
                pkgTxPush(rxValue.c_str(), rxValue.length(), 1, SendMode);
            }
            else if (config.bt_mode == 2)
            {
                // KISS MODE
                size_t num = SerialBT.available();
                for (int i = 0; i < num; i++)
                {
                    kiss_serial((uint8_t)SerialBT.read());
                }
            }
            else if (config.bt_mode == 3)
            { // AT COMMAND
                String cmd = SerialBT.readStringUntil('\n');
                cmd.trim();
                String ret = handleATCommand(String((char *)cmd.c_str()));
                if (ret != "")
                    SerialBT.println(ret);
                log_d("AT-Command response: %s", ret.c_str());
            }
        }
#endif
#endif

        if ((int32_t)(millis() - timeSlot) >= 0)
        {
            pkgTxSend();
            timeSlot = millis() + 100;
        }

        if (config.trk_en)
        { // TRACKER MODE
            if (config.trk_sts_interval > 10)
            {
                if (millis() > trkSTSInterval)
                {
                    trkSTSInterval = millis() + (config.trk_sts_interval * 1000);
                    tracker_status(config.trk_status);
                }
            }
            if (millis() > tickInterval)
            {
                tickInterval = millis() + 1000;

                tx_counter++;
                // log_d("TRACKER tx_counter=%d\t INTERVAL=%d\n", tx_counter, tx_interval);
                //   Check interval timeout
                if (config.trk_smartbeacon && config.trk_gps)
                {
                    if ((gps.satellites.value() > 3) && (gps.hdop.hdop() < 10))
                    {
                        if (tx_counter > tx_interval)
                        {
                            if (tx_counter > config.trk_mininterval)
                                EVENT_TX_POSITION = 4;
                        }
                        else
                        {
                            if (tx_counter >= (tx_interval + 5))
                            {
                                EVENT_TX_POSITION = 5;
                            }
                        }
                    }
                }
                else if (tx_counter > tx_interval)
                {
                    // if (tx_counter > config.trk_slowinterval)
                    //{
                    EVENT_TX_POSITION = 6;
                    tx_interval = config.trk_interval;
                    //}
                }

                // if (config.trk_gps && gps.speed.isValid() && gps.location.isValid() && gps.course.isValid() && (gps.hdop.hdop() < 10.0) && (gps.satellites.value() > 3))
                // if (config.trk_gps && gps.speed.isValid() && gps.location.isValid() && gps.course.isValid())
                if (config.trk_gps)
                {
                    SB_SPEED_OLD = SB_SPEED;
                    if (gps.satellites.value() > 3 && gps.hdop.hdop() < 10)
                    {
                        SB_SPEED = (unsigned char)gps.speed.kmph();
                        // if (gps.course.isUpdated())
                        if (gps.speed.kmph() > config.trk_lspeed)
                            SB_HEADING = (int16_t)gps.course.deg();
                    }
                    else
                    {
                        if (SB_SPEED > 0)
                            SB_SPEED--;
                    }
                    if (config.trk_smartbeacon) // SMART BEACON CAL
                    {
                        if (SB_SPEED < config.trk_lspeed && SB_SPEED_OLD > config.trk_lspeed) // Speed slow down to STOP
                        {                                                                     // STOPING
                            SB_SPEED_OLD = 0;
                            if (tx_counter > config.trk_mininterval)
                            {
                                EVENT_TX_POSITION = 7;
                                tx_interval = config.trk_slowinterval;
                            }
                        }
                        else
                        {
                            smartbeacon();
                        }
                    }
                    else if (tx_counter > tx_interval)
                    { // send gps location
                        if (gps.location.isValid() && gps.hdop.hdop() < 10)
                        {
                            EVENT_TX_POSITION = 8;
                            tx_interval = config.trk_interval;
                        }
                    }
                }
            }

            if (EVENT_TX_POSITION > 0)
            {
                String rawData;
                String cmn = "";
                Sleep_Activate &= ~ACTIVATE_TRACKER;
                StandByTick = millis() + (5000);
                if (config.trk_tlm_interval > 0)
                {
                    trkTlmInvCount++;
                    if ((trkTlmInvCount >= config.trk_tlm_interval) || (TLM_SEQ == 0) || (config.trk_smartbeacon && (tx_interval == config.trk_slowinterval)))
                    {
                        trkTlmInvCount = 0;
                        if (config.trk_tlm_sensor[0] | config.trk_tlm_sensor[1] | config.trk_tlm_sensor[2] | config.trk_tlm_sensor[3] | config.trk_tlm_sensor[4])
                        {
                            char tlm_result[100];
                            char tlm_data[200];
                            size_t tlm_sz;
                            if ((TLM_SEQ % 100) == 0)
                            {
                                char rawInfo[100];
                                char name[10];
                                sprintf(rawInfo, "PARM.");
                                int i, c = 0;
                                for (i = 0; i < 5; i++)
                                {
                                    if (config.trk_tlm_sensor[i] == 0)
                                    {
                                        c++;
                                        continue;
                                    }
                                    else
                                    {
                                        if (i > 0)
                                            strcat(rawInfo, ",");
                                        sprintf(name, "%s", config.trk_tlm_PARM[i]);
                                        strcat(rawInfo, name);
                                    }
                                }
                                for (int n = c + 8; n > 0; n--)
                                {
                                    strcat(rawInfo, ",");
                                }
                                sendTelemetry_trk(rawInfo, 5000);
                                memset(rawInfo, 0, sizeof(rawInfo));
                                sprintf(rawInfo, "UNIT.");
                                c = 0;
                                for (i = 0; i < 5; i++)
                                {
                                    if (config.trk_tlm_sensor[i] == 0)
                                    {
                                        c++;
                                        continue;
                                    }
                                    else
                                    {
                                        if (i > 0)
                                            strcat(rawInfo, ",");
                                        sprintf(name, "%s", config.trk_tlm_UNIT[i]);
                                        strcat(rawInfo, name);
                                    }
                                }
                                for (int n = c + 8; n > 0; n--)
                                {
                                    strcat(rawInfo, ",");
                                }
                                sendTelemetry_trk(rawInfo, 10000);
                                memset(rawInfo, 0, sizeof(rawInfo));
                                sprintf(rawInfo, "EQNS.");
                                c = 0;
                                for (i = 0; i < 5; i++)
                                {
                                    if (config.trk_tlm_sensor[i] == 0)
                                    {
                                        c++;
                                        continue;
                                    }
                                    else
                                    {
                                        if (i > 0)
                                            strcat(rawInfo, ",");
                                        if (fmod(config.trk_tlm_EQNS[i][0], 1) == 0)
                                            sprintf(name, "%0.f", config.trk_tlm_EQNS[i][0]);
                                        else
                                            sprintf(name, "%.3f", config.trk_tlm_EQNS[i][0]);
                                        strcat(rawInfo, name);
                                        if (fmod(config.trk_tlm_EQNS[i][1], 1) == 0)
                                            sprintf(name, ",%0.f", config.trk_tlm_EQNS[i][1]);
                                        else
                                            sprintf(name, ",%.3f", config.trk_tlm_EQNS[i][1]);
                                        strcat(rawInfo, name);
                                        if (fmod(config.trk_tlm_EQNS[i][2], 1) == 0)
                                            sprintf(name, ",%0.f", config.trk_tlm_EQNS[i][2]);
                                        else
                                            sprintf(name, ",%.3f", config.trk_tlm_EQNS[i][2]);
                                        strcat(rawInfo, name);
                                    }
                                }
                                for (int n = c; n > 0; n--)
                                {
                                    strcat(rawInfo, ",");
                                    sprintf(name, "0");
                                    strcat(rawInfo, name);
                                    sprintf(name, ",1");
                                    strcat(rawInfo, name);
                                    sprintf(name, ",0");
                                    strcat(rawInfo, name);
                                }
                                // strcat(rawInfo, ",");
                                sendTelemetry_trk(rawInfo, 15000);
                            }

                            if (++TLM_SEQ > 8279)
                                TLM_SEQ = 0;
                            memset(tlm_data, 0, 200);
                            memset(tlm_result, 0, 100);
                            int n = 0;
                            bool visable = true;
                            sprintf(tlm_data, "%i", TLM_SEQ);
                            for (int s = 0; s < 5; s++)
                            {
                                if (config.trk_tlm_sensor[s] == 0)
                                {
                                    continue;
                                    // strcat(tlm_data, "0");
                                }
                                else
                                {
                                    strcat(tlm_data, ",");
                                    int sen_idx = config.trk_tlm_sensor[s] - 1;
                                    double data = 0;
                                    if (sen[sen_idx].visable){
                                        data = sen[sen_idx].sample;
                                    }else{
                                        visable=false;
                                        break;
                                    }
                                    double precision = pow(10.0f, (double)config.trk_tlm_precision[s]);
                                    int val = (int)((data + config.trk_tlm_offset[s]) * precision);
                                    // log_d("s:%d Data:%.2f /tPresion:%.5f /tOffset:%.5f/t Val:%d",s,sen[sen_idx].sample,precision,config.trk_tlm_offset[s],val);
                                    if (val > 8280)
                                        val = 8280;
                                    if (val < 0)
                                        val = 0;
                                    char strVal[10]; 
                                    sprintf(strVal, "%i", val);
                                    strcat(tlm_data, strVal);
                                }
                            }
                            // log_d("TLM_DATA:%s",tlm_data);
                            //  sprintf(tlm_data, "%i,%i,%i,%i", TLM_SEQ, (int)(VBat * 100), int(TempNTC * 100), gps.satellites.value());
                            if(visable){
                                telemetry_base91(tlm_data, tlm_result, tlm_sz);
                                cmn = String(tlm_result);
                            }
                        }
                    }
                }

                if (config.trk_loc2rf)
                {
                    if (config.trk_rssi)
                    {
                        cmn += " ?RSSI";
                    }
                    if (config.trk_snr)
                    {
                        cmn += " ?SNR";
                    }
                    if (config.trk_freqerr)
                    {
                        cmn += " ?FREQ";
                    }
                }

                if (config.trk_gps) // TRACKER by GPS
                {
                    rawData = trk_gps_postion(cmn);
#ifdef LOG_FILE
                    if (config.log & LOG_TRACKER)
                    {
                        logTracker(gps.location.lat(), gps.location.lng(), gps.speed.kmph(), gps.course.deg());
                    }
#endif
                }
                else // TRACKER by FIX position
                {
                    rawData = trk_fix_position(cmn);
#ifdef LOG_FILE
                    if (config.log & LOG_TRACKER)
                    {
                        logTracker(config.trk_lat, config.trk_lon, 0, 0);
                    }
#endif
                }

                log_d("TRACKER RAW: %s\n", rawData.c_str());
                log_d("TRACKER EVENT_TX_POSITION=%d\t INTERVAL=%d\n", EVENT_TX_POSITION, tx_interval);
                tx_counter = 0;
                EVENT_TX_POSITION = 0;
                last_heading = SB_HEADING;
#if defined OLED || defined ST7735_160x80
                if (config.trk_gps)
                {
                    // if (gps.location.isValid() && (gps.hdop.hdop() < 10.0))
                    sprintf(sts, "POSITION GPS\nSPD %dkPh/%d\nINTERVAL %ds", SB_SPEED, SB_HEADING, tx_interval);
                    // else
                    //     sprintf(sts, "POSITION GPS\nGPS INVALID\nINTERVAL %ds", tx_interval);
                }
                else
                {
                    sprintf(sts, "POSITION FIX\nINTERVAL %ds", tx_interval);
                }
                char name[12];
                if (strlen(config.trk_item) > 3)
                {
                    sprintf(name, "%s", config.trk_item);
                }
                else
                {
                    if (config.trk_ssid > 0)
                        sprintf(name, "%s-%d", config.trk_mycall, config.trk_ssid);
                    else
                        sprintf(name, "%s", config.trk_mycall);
                }
#endif
                uint8_t SendMode = 0;
                if (config.trk_loc2rf)
                    SendMode |= RF_CHANNEL;
                if (config.trk_loc2inet)
                    SendMode |= INET_CHANNEL;
#ifdef RF2
                if (config.trk_loc2rf2)
                    SendMode |= RF2_CHANNEL;
#endif
                pkgTxPush(rawData.c_str(), rawData.length(), 0, SendMode);

#if defined OLED || defined ST7735_160x80
                pushTxDisp(TXCH_RF, name, sts);
#endif
                rawData.clear();
                cmn.clear();
            }
        }

        // LOAD DATA incomming
        bool newIGatePkg = false;
        bool newDigiPkg = false;
        if (rxPkgType inPkg; rxQueue && xQueueReceive(rxQueue, &inPkg, 0) == pdPASS)
        {
            String tnc2 = "";
            prepareRxMessage(incomingPacket, inPkg);
            const rfRxInfoType rxInfo = inPkg.rf;
            packet2Raw(tnc2, incomingPacket);
            newIGatePkg = true;
            newDigiPkg = true;
            if (config.ext_tnc_enable)
            {
                if (config.ext_tnc_channel > 0 && config.ext_tnc_channel < 5)
                {
                    if (config.ext_tnc_mode == 1)
                    {
                        // KISS MODE
                        uint8_t pkg[KISS_MAX_PACKET_LEN];
                        int sz = kiss_wrapper(pkg);
                        if (config.ext_tnc_channel == 1)
                        {
                            Serial0.write(pkg, sz);
                        }
                        else if (config.ext_tnc_channel == 2)
                        {
                            Serial1.write(pkg, sz);
                        }
#if SOC_UART_NUM > 2
                        else if (config.ext_tnc_channel == 3)
                        {
                            Serial2.write(pkg, sz);
                        }
#endif
                        else if (config.ext_tnc_channel == 4)
                        {
                            Serial.write(pkg, sz);
                        }
                    }
                    else if (config.ext_tnc_mode == 2)
                    {
                        // TNC2
                        if (config.ext_tnc_channel == 1)
                        {
                            Serial0.println(tnc2);
                        }
                        else if (config.ext_tnc_channel == 2)
                        {
                            Serial1.println(tnc2);
                        }
#if SOC_UART_NUM > 2
                        else if (config.ext_tnc_channel == 3)
                        {
                            Serial2.println(tnc2);
                        }
#endif
                        else if (config.ext_tnc_channel == 4)
                        {
                            Serial.println(tnc2);
                        }
                    }
                }
            }
#ifdef BLUETOOTH
            if (config.bt_master)
            { // Output TNC2RAW to BT Serial
              // SerialBT.println(tnc2);
                if (config.bt_mode == 1 || config.bt_mode == 3)
                {
                    char *rawP = (char *)malloc(tnc2.length());
                    memcpy(rawP, tnc2.c_str(), tnc2.length());
#if defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32C6)
                    SerialBT.write((uint8_t *)rawP, tnc2.length());
#else
                    if (NuSerial.isConnected())
                    {
                        NuSerial.write((uint8_t *)rawP, tnc2.length());
                    }
#endif
                    free(rawP);
                }
                else if (config.bt_mode == 2)
                { // KISS
                    uint8_t pkg[KISS_MAX_PACKET_LEN];
                    int sz = kiss_wrapper(pkg);
#if defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32C6)
                    SerialBT.write(pkg, sz);
#else
                    if (NuSerial.isConnected())
                    {
                        NuSerial.write(pkg, sz);
                    }
#endif
                }
            }
#endif

#ifdef MQTT
            if (config.en_mqtt && clientMQTT.connected() && (config.mqtt_topic_flag & MQTT_TOPIC_TNC))
            {
                log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, tnc2.c_str());
                clientMQTT.publish(config.mqtt_topic, tnc2.c_str());
            }
#endif

            log_d("RX: %s", tnc2.c_str());

            // SerialBT.println(tnc2);
            uint16_t type = pkgType((char *)incomingPacket.info);
            if (!(type & FILTER_THIRDPARTY))
            {
                char call[11];
                if (incomingPacket.src.ssid > 0)
                    snprintf(call, sizeof(call), "%s-%d", incomingPacket.src.call, incomingPacket.src.ssid);
                else
                    snprintf(call, sizeof(call), "%s", incomingPacket.src.call);

                char *rawP = (char *)calloc(tnc2.length() + 1, sizeof(char));
                if (rawP)
                {
                    memset(rawP, 0, tnc2.length() + 1);
                    memcpy(rawP, tnc2.c_str(), tnc2.length());
                    int idx = pkgListUpdate(call, rawP, type, 0, &rxInfo);

#if defined OLED || defined ST7735_160x80
                    if (idx >= 0 && config.rx_display && config.dispRF && (type & config.dispFilter))
                        pushRxDisp(rawP, tnc2.length());
#endif
                    free(rawP);
                }
            }
            if (config.msg_enable && (type & FILTER_MESSAGE))
            {
                handleIncomingAPRS(tnc2);
            }

            lastPkg = true;
            lastPkgRaw = tnc2;
            handle_ws();
            // ESP_BT.println(tnc2);
            tnc2.clear();
        }

        // IGate Process
        if (config.igate_en)
        {
            if (config.igate_sts_interval > 10)
            {
                if (millis() > igateSTSInterval)
                {
                    igateSTSInterval = millis() + (config.igate_sts_interval * 1000);
                    igate_status(config.igate_status);
                }
            }
            // IGATE Position
            if (config.igate_bcn)
            {
                if (millis() > iGatetickInterval)
                {

                    String rawData = "";
                    if (config.igate_gps)
                    { // IGATE Send GPS position
                        if (gps.location.isValid())
                        {
                            rawData = igate_position(gps.location.lat(), gps.location.lng(), gps.altitude.meters(), "");
#ifdef LOG_FILE
                            if (config.log & LOG_IGATE)
                            {
                                logIGate(gps.location.lat(), gps.location.lng(), gps.speed.kmph(), gps.course.deg());
                            }
#endif
                        }
                    }
                    else
                    { // IGATE Send fix position
                        rawData = igate_position(config.igate_lat, config.igate_lon, config.igate_alt, "");
#ifdef LOG_FILE
                        if (config.log & LOG_TRACKER)
                        {
                            logIGate(config.igate_lat, config.igate_lon, 0, 0);
                        }
#endif
                    }
                    if (rawData != "")
                    {
                        iGatetickInterval = millis() + (config.igate_interval * 1000);
                        Sleep_Activate &= ~ACTIVATE_IGATE;
                        StandByTick = millis() + (5000);
                        if (config.igate_tlm_interval > 0)
                        {
                            igateTlmInvCount++;
                            if ((igateTlmInvCount >= config.igate_tlm_interval) || (TLM_SEQ == 0))
                            {
                                igateTlmInvCount = 0;
                                if (config.igate_tlm_sensor[0] | config.igate_tlm_sensor[1] | config.igate_tlm_sensor[2] | config.igate_tlm_sensor[3] | config.igate_tlm_sensor[4])
                                {
                                    char tlm_result[100];
                                    char tlm_data[200];
                                    size_t tlm_sz;
                                    if ((IGATE_TLM_SEQ % 100) == 0)
                                    {
                                        char rawInfo[100];
                                        char name[10];
                                        sprintf(rawInfo, "PARM.");
                                        int i, c = 0;
                                        for (i = 0; i < 5; i++)
                                        {
                                            if (config.igate_tlm_sensor[i] == 0)
                                            {
                                                c++;
                                                continue;
                                            }
                                            else
                                            {
                                                if (i > 0)
                                                    strcat(rawInfo, ",");
                                                sprintf(name, "%s", config.igate_tlm_PARM[i]);
                                                strcat(rawInfo, name);
                                            }
                                        }
                                        for (int n = c + 8; n > 0; n--)
                                        {
                                            strcat(rawInfo, ",");
                                        }
                                        sendTelemetry_igate(rawInfo, 3000);
                                        memset(rawInfo, 0, sizeof(rawInfo));
                                        sprintf(rawInfo, "UNIT.");
                                        c = 0;
                                        for (i = 0; i < 5; i++)
                                        {
                                            if (config.igate_tlm_sensor[i] == 0)
                                            {
                                                c++;
                                                continue;
                                            }
                                            else
                                            {
                                                if (i > 0)
                                                    strcat(rawInfo, ",");
                                                sprintf(name, "%s", config.igate_tlm_UNIT[i]);
                                                strcat(rawInfo, name);
                                            }
                                        }
                                        for (int n = c + 8; n > 0; n--)
                                        {
                                            strcat(rawInfo, ",");
                                        }
                                        sendTelemetry_igate(rawInfo, 6000);
                                        memset(rawInfo, 0, sizeof(rawInfo));
                                        sprintf(rawInfo, "EQNS.");
                                        c = 0;
                                        for (i = 0; i < 5; i++)
                                        {
                                            if (config.igate_tlm_sensor[i] == 0)
                                            {
                                                c++;
                                                continue;
                                            }
                                            else
                                            {
                                                if (i > 0)
                                                    strcat(rawInfo, ",");
                                                if (fmod(config.igate_tlm_EQNS[i][0], 1) == 0)
                                                    sprintf(name, "%0.f", config.igate_tlm_EQNS[i][0]);
                                                else
                                                    sprintf(name, "%.3f", config.igate_tlm_EQNS[i][0]);
                                                strcat(rawInfo, name);
                                                if (fmod(config.igate_tlm_EQNS[i][1], 1) == 0)
                                                    sprintf(name, ",%0.f", config.igate_tlm_EQNS[i][1]);
                                                else
                                                    sprintf(name, ",%.3f", config.igate_tlm_EQNS[i][1]);
                                                strcat(rawInfo, name);
                                                if (fmod(config.igate_tlm_EQNS[i][2], 1) == 0)
                                                    sprintf(name, ",%0.f", config.igate_tlm_EQNS[i][2]);
                                                else
                                                    sprintf(name, ",%.3f", config.igate_tlm_EQNS[i][2]);
                                                strcat(rawInfo, name);
                                            }
                                        }
                                        for (int n = c; n > 0; n--)
                                        {
                                            strcat(rawInfo, ",");
                                            sprintf(name, "0");
                                            strcat(rawInfo, name);
                                            sprintf(name, ",1");
                                            strcat(rawInfo, name);
                                            sprintf(name, ",0");
                                            strcat(rawInfo, name);
                                        }
                                        // strcat(rawInfo, ",");
                                        sendTelemetry_igate(rawInfo, 9000);
                                    }

                                    if (++IGATE_TLM_SEQ > 8279)
                                        IGATE_TLM_SEQ = 0;
                                    memset(tlm_data, 0, 200);
                                    memset(tlm_result, 0, 100);
                                    int n = 0;
                                    bool visable=true;
                                    sprintf(tlm_data, "%i", IGATE_TLM_SEQ);
                                    for (int s = 0; s < 5; s++)
                                    {
                                        if (config.igate_tlm_sensor[s] == 0)
                                        {
                                            continue;
                                            // strcat(tlm_data, "0");
                                        }
                                        else
                                        {
                                            strcat(tlm_data, ",");
                                            int sen_idx = config.igate_tlm_sensor[s] - 1;
                                            double data = 0;
                                            if (sen[sen_idx].visable){
                                                data = sen[sen_idx].sample;
                                            }else{
                                                visable=false;
                                                break;
                                            }
                                            double precision = pow(10.0f, (double)config.igate_tlm_precision[s]);
                                            int val = (int)((data + config.igate_tlm_offset[s]) * precision);
                                            // log_d("s:%d Data:%.2f /tPresion:%.5f /tOffset:%.5f/t Val:%d",s,sen[sen_idx].sample,precision,config.trk_tlm_offset[s],val);
                                            if (val > 8280)
                                                val = 8280;
                                            if (val < 0)
                                                val = 0;
                                            char strVal[10];
                                            sprintf(strVal, "%i", val);
                                            strcat(tlm_data, strVal);
                                        }
                                    }
                                    // log_d("TLM_DATA:%s",tlm_data);
                                    //  sprintf(tlm_data, "%i,%i,%i,%i", TLM_SEQ, (int)(VBat * 100), int(TempNTC * 100), gps.satellites.value());
                                    if(visable){
                                        telemetry_base91(tlm_data, tlm_result, tlm_sz);
                                        rawData += String(tlm_result);
                                    }
                                }
                            }
                        }
                        if (strlen(config.igate_comment) > 0)
                        {
                            rawData += String(config.igate_comment);
                        }

                        log_d("IGATE_POSITION: %s", rawData.c_str());

                        if (config.igate_gps)
                            sprintf(sts, "POSITION GPS\nINTERVAL %ds", tx_interval);
                        else
                            sprintf(sts, "POSITION FIX\nINTERVAL %ds", tx_interval);

                        uint8_t SendMode = 0;
                        if (config.igate_loc2rf)
                            SendMode |= RF_CHANNEL;
                        if (config.igate_loc2inet)
                            SendMode |= INET_CHANNEL;
#ifdef RF2
                        if (config.igate_loc2rf2)
                            SendMode |= RF2_CHANNEL;
#endif
                        pkgTxPush(rawData.c_str(), rawData.length(), 0, SendMode);
#if defined OLED || defined ST7735_160x80
                        pushTxDisp(TXCH_RF, "TX IGATE", sts);
#endif
                    }
                }
            }
            // IGATE send to inet
            if ((newIGatePkg && aprsClient.connected() == true))
            {
                newIGatePkg = false;
                // if (config.rf2inet && aprsClient.connected())
                if (config.rf2inet)
                {
                    int ret = 0;
                    uint16_t type = pkgType((const char *)&incomingPacket.info[0]);
                    // IGate Filter RF->INET
                    if ((config.rf2inetFilter & FILTER_ENABLE_ALL) || (type & config.rf2inetFilter))
                        ret = igateProcess(incomingPacket);
                    if (ret == 0)
                    {
                        status.dropCount++;
                        // igateTLM.DROP++;
                    }
                    else
                    {
                        status.rf2inet++;
                        // igateTLM.RF2INET++;
                    }
                }
            }
        }

        // Digi Repeater Process
        if (config.digi_en || (config.digi_auto && !aprsClient.receiving()))
        {
            if (config.digi_sts_interval > 10)
            {
                if (millis() > digiSTSInterval)
                {
                    digiSTSInterval = millis() + (config.digi_sts_interval * 1000);
                    digi_status(config.digi_status);
                }
            }
            // DIGI Position
            if (config.digi_bcn)
            {
                if (millis() > DiGiInterval)
                {
                    DiGiInterval = millis() + (config.digi_interval * 1000);
                    String rawData;
                    if (config.digi_gps)
                    { // DIGI Send GPS position
                        if (gps.location.isValid())
                        {
                            rawData = digi_position(gps.location.lat(), gps.location.lng(), gps.altitude.meters(), "");
#ifdef LOG_FILE
                            if (config.log & LOG_DIGI)
                            {
                                logDigi(gps.location.lat(), gps.location.lng(), gps.speed.kmph(), gps.course.deg());
                            }
#endif
                        }
                    }
                    else
                    { // DIGI Send fix position
                        rawData = digi_position(config.digi_lat, config.digi_lon, config.digi_alt, "");
#ifdef LOG_FILE
                        if (config.log & LOG_DIGI)
                        {
                            logDigi(config.digi_lat, config.digi_lon, 0, 0);
                        }
#endif
                    }
                    if (rawData != "")
                    {
                        Sleep_Activate &= ~ACTIVATE_DIGI;
                        StandByTick = millis() + (5000);
                        if (config.digi_tlm_interval > 0)
                        {
                            digiTlmInvCount++;
                            if ((digiTlmInvCount >= config.digi_tlm_interval) || (TLM_SEQ == 0))
                            {
                                digiTlmInvCount = 0;
                                if (config.digi_tlm_sensor[0] | config.digi_tlm_sensor[1] | config.digi_tlm_sensor[2] | config.digi_tlm_sensor[3] | config.digi_tlm_sensor[4])
                                {
                                    char tlm_result[100];
                                    char tlm_data[200];
                                    size_t tlm_sz;
                                    if ((DIGI_TLM_SEQ % 100) == 0)
                                    {
                                        char rawInfo[100];
                                        char name[10];
                                        sprintf(rawInfo, "PARM.");
                                        int i, c = 0;
                                        for (i = 0; i < 5; i++)
                                        {
                                            if (config.digi_tlm_sensor[i] == 0)
                                            {
                                                c++;
                                                continue;
                                            }
                                            else
                                            {
                                                if (i > 0)
                                                    strcat(rawInfo, ",");
                                                sprintf(name, "%s", config.digi_tlm_PARM[i]);
                                                strcat(rawInfo, name);
                                            }
                                        }
                                        for (int n = c + 8; n > 0; n--)
                                        {
                                            strcat(rawInfo, ",");
                                        }
                                        sendTelemetry_digi(rawInfo, 6000);
                                        memset(rawInfo, 0, sizeof(rawInfo));
                                        sprintf(rawInfo, "UNIT.");
                                        c = 0;
                                        for (i = 0; i < 5; i++)
                                        {
                                            if (config.digi_tlm_sensor[i] == 0)
                                            {
                                                c++;
                                                continue;
                                            }
                                            else
                                            {
                                                if (i > 0)
                                                    strcat(rawInfo, ",");
                                                sprintf(name, "%s", config.digi_tlm_UNIT[i]);
                                                strcat(rawInfo, name);
                                            }
                                        }
                                        for (int n = c + 8; n > 0; n--)
                                        {
                                            strcat(rawInfo, ",");
                                        }
                                        sendTelemetry_digi(rawInfo, 11000);
                                        memset(rawInfo, 0, sizeof(rawInfo));
                                        sprintf(rawInfo, "EQNS.");
                                        c = 0;
                                        for (i = 0; i < 5; i++)
                                        {
                                            if (config.digi_tlm_sensor[i] == 0)
                                            {
                                                c++;
                                                continue;
                                            }
                                            else
                                            {
                                                if (i > 0)
                                                    strcat(rawInfo, ",");
                                                if (fmod(config.digi_tlm_EQNS[i][0], 1) == 0)
                                                    sprintf(name, "%0.f", config.digi_tlm_EQNS[i][0]);
                                                else
                                                    sprintf(name, "%.3f", config.digi_tlm_EQNS[i][0]);
                                                strcat(rawInfo, name);
                                                if (fmod(config.digi_tlm_EQNS[i][1], 1) == 0)
                                                    sprintf(name, ",%0.f", config.digi_tlm_EQNS[i][1]);
                                                else
                                                    sprintf(name, ",%.3f", config.digi_tlm_EQNS[i][1]);
                                                strcat(rawInfo, name);
                                                if (fmod(config.digi_tlm_EQNS[i][2], 1) == 0)
                                                    sprintf(name, ",%0.f", config.digi_tlm_EQNS[i][2]);
                                                else
                                                    sprintf(name, ",%.3f", config.digi_tlm_EQNS[i][2]);
                                                strcat(rawInfo, name);
                                            }
                                        }
                                        for (int n = c; n > 0; n--)
                                        {
                                            strcat(rawInfo, ",");
                                            sprintf(name, "0");
                                            strcat(rawInfo, name);
                                            sprintf(name, ",1");
                                            strcat(rawInfo, name);
                                            sprintf(name, ",0");
                                            strcat(rawInfo, name);
                                        }
                                        // strcat(rawInfo, ",");
                                        sendTelemetry_digi(rawInfo, 16000);
                                    }

                                    if (++DIGI_TLM_SEQ > 8279)
                                        DIGI_TLM_SEQ = 0;
                                    memset(tlm_data, 0, 200);
                                    memset(tlm_result, 0, 100);
                                    int n = 0;
                                    bool visable=true;
                                    sprintf(tlm_data, "%i", DIGI_TLM_SEQ);
                                    for (int s = 0; s < 5; s++)
                                    {
                                        if (config.digi_tlm_sensor[s] == 0)
                                        {
                                            continue;
                                            // strcat(tlm_data, "0");
                                        }
                                        else
                                        {
                                            strcat(tlm_data, ",");
                                            int sen_idx = config.digi_tlm_sensor[s] - 1;
                                            double data = 0;
                                            if (sen[sen_idx].visable){
                                                data = sen[sen_idx].sample;
                                            }else{
                                                visable=false;
                                                break;
                                            }
                                            double precision = pow(10.0f, (double)config.digi_tlm_precision[s]);
                                            int val = (int)((data + config.digi_tlm_offset[s]) * precision);
                                            // log_d("s:%d Data:%.2f /tPresion:%.5f /tOffset:%.5f/t Val:%d",s,sen[sen_idx].sample,precision,config.trk_tlm_offset[s],val);
                                            if (val > 8280)
                                                val = 8280;
                                            if (val < 0)
                                                val = 0;
                                            char strVal[10];
                                            sprintf(strVal, "%i", val);
                                            strcat(tlm_data, strVal);
                                        }
                                    }
                                    // log_d("TLM_DATA:%s",tlm_data);
                                    //  sprintf(tlm_data, "%i,%i,%i,%i", TLM_SEQ, (int)(VBat * 100), int(TempNTC * 100), gps.satellites.value());
                                    if(visable){
                                        telemetry_base91(tlm_data, tlm_result, tlm_sz);
                                        rawData += String(tlm_result);
                                    }
                                }
                            }
                        }
                        if (strlen(config.digi_comment) > 0)
                        {
                            rawData += String(config.digi_comment);
                        }

                        log_d("DIGI_POSITION: %s", rawData.c_str());

                        if (config.digi_gps)
                            sprintf(sts, "POSITION GPS\nINTERVAL %ds", tx_interval);
                        else
                            sprintf(sts, "POSITION FIX\nINTERVAL %ds", tx_interval);

                        uint8_t SendMode = 0;
                        if (config.digi_loc2rf)
                            SendMode |= RF_CHANNEL;
                        if (config.digi_loc2inet)
                            SendMode |= INET_CHANNEL;
#ifdef RF2
                        if (config.digi_loc2rf2)
                            SendMode |= RF2_CHANNEL;
#endif
                        pkgTxPush(rawData.c_str(), rawData.length(), 0, SendMode);
#if defined OLED || defined ST7735_160x80
                        pushTxDisp(TXCH_RF, "TX DIGI POS", sts);
#endif
                    }
                    rawData.clear();
                }
            }

            // Repeater packet
            if (newDigiPkg)
            {
                newDigiPkg = false;
                uint16_t type = pkgType((const char *)&incomingPacket.info[0]);
                Sleep_Activate &= ~ACTIVATE_DIGI;
                StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                // Digi repeater filter
                if ((type & config.digiFilter))
                {
                    // Capture the original destination before digiProcess edits the SSID.
                    const DigiKey key = DigiKey::from(incomingPacket);
                    int dlyFlag = suppressDigi(incomingPacket, key) ? 0 : digiProcess(incomingPacket);
                    if (dlyFlag > 0)
                    {
                        int digiDelay;
                        if (dlyFlag == 1)
                        {
                            digiDelay = 0;
                        }
                        else
                        {
                            if (config.digi_delay == 0)
                            { // Auto mode
                              // if (digiCount > 20)
                              //   digiDelay = random(5000);
                              // else if (digiCount > 10)
                              //   digiDelay = random(3000);
                              // else if (digiCount > 0)
                              //   digiDelay = random(1500);
                              // else
                                digiDelay = random(100);
                            }
                            else
                            {
                                digiDelay = random(config.digi_delay);
                            }
                        }

                        String digiPkg;
                        packet2Raw(digiPkg, incomingPacket);
                        log_d("DIGI_REPEAT: %s", digiPkg.c_str());
                        log_d("DIGI delay=%d ms.", digiDelay);
                        if (pkgTxPush(digiPkg.c_str(), digiPkg.length(), digiDelay, RF_CHANNEL, &key))
                        {
                            status.digiCount++;
#if defined OLED || defined ST7735_160x80
                            sprintf(sts, "--src call--\n%s\nDelay: %dms.", incomingPacket.src.call, digiDelay);
                            pushTxDisp(TXCH_DIGI, "DIGI REPEAT", sts);
#endif
                        }
                        else if (digiPkg.length() < sizeof(txQueue[0].Info))
                            status.dropCount++;
                    }
                }
            }
        }

        // Weather
        if (config.wx_en)
        {
            if (millis() > WxInterval)
            {

                String rawData = "";
                if (config.wx_gps)
                { // Wx Send GPS position
                    if (gps.location.isValid())
                    {
                        rawData = wx_report(gps.location.lat(), gps.location.lng(), gps.altitude.meters(), "");
#ifdef LOG_FILE
                        if (config.log & LOG_WX)
                        {
                            logWeather(gps.location.lat(), gps.location.lng(), gps.speed.kmph(), gps.course.deg());
                        }
#endif
                    }
                }
                else
                { // Wx Send fix position
                    rawData = wx_report(config.wx_lat, config.wx_lon, config.wx_alt, "");
#ifdef LOG_FILE
                    if (config.log & LOG_WX)
                    {
                        logWeather(config.wx_lat, config.wx_lon, 0, 0);
                    }
#endif
                }
                if (!rawData.isEmpty())
                {
                    WxInterval = millis() + (config.wx_interval * 1000);
                    Sleep_Activate &= ~ACTIVATE_WX;
                    StandByTick = millis() + (5000);
                    log_d("WX_REPORT: %s", rawData.c_str());
                    uint8_t SendMode = 0;
                    if (config.wx_2rf)
                        SendMode |= RF_CHANNEL;
                    if (config.wx_2inet)
                        SendMode |= INET_CHANNEL;
#ifdef RF2
                    if (config.wx_2rf2)
                        SendMode |= RF2_CHANNEL;
#endif
                    pkgTxPush(rawData.c_str(), rawData.length(), 0, SendMode);
#ifdef OLED
                    sprintf(sts, "--src call--\n%s\nDelay: %dms.", config.wx_mycall, (config.wx_interval * 1000));
                    pushTxDisp(TXCH_RF, "WX REPORT", sts);
#endif
                }
                else
                {
                    WxInterval = millis() + (10 * 1000);
                }
#ifdef MQTT
                if (config.en_mqtt && (config.mqtt_topic_flag & MQTT_TOPIC_WX) && clientMQTT.connected())
                {
                    char payload[500];
                    char topic[100];
                    if (strlen(config.wx_object) < 3)
                        sprintf(topic, "/%s/WEATHER/sample", config.wx_mycall);
                    else
                        sprintf(topic, "/%s/WEATHER/sample", config.wx_object);
                    getWxJson(&payload[0], false);
                    log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, payload);
                    clientMQTT.publish(config.mqtt_topic, payload);
                }
#endif
            }
#ifdef MQTT
            if (millis() > WxIntervalAvg)
            {
                WxIntervalAvg = millis() + (600 * 1000);
                if (config.en_mqtt && (config.mqtt_topic_flag & MQTT_TOPIC_WX) && clientMQTT.connected())
                {
                    char payload[500];
                    char topic[100];
                    if (strlen(config.wx_object) < 3)
                        sprintf(topic, "/%s/WEATHER/average", config.wx_mycall);
                    else
                        sprintf(topic, "/%s/WEATHER/average", config.wx_object);
                    getWxJson(&payload[0], true);
                    log_d("Publish MQTT Topic: %s Payload: %s", topic, payload);
                    clientMQTT.publish(topic, payload);
                }
            }
#endif
        }

        if (config.tlm0_en)
        {
            if (systemTLM.ParmTimeout < millis())
            {
                systemTLM.ParmTimeout = millis() + (config.tlm0_info_interval * 1000);
                char rawInfo[100];
                char name[10];
                sprintf(rawInfo, "PARM.");
                for (int i = 0; i < 13; i++)
                {
                    if (i > 0)
                        strcat(rawInfo, ",");
                    sprintf(name, "%s", config.tlm0_PARM[i]);
                    strcat(rawInfo, name);
                }
                sendTelemetry_0(rawInfo, true);
                memset(rawInfo, 0, sizeof(rawInfo));
                sprintf(rawInfo, "UNIT.");
                for (int i = 0; i < 13; i++)
                {
                    if (i > 0)
                        strcat(rawInfo, ",");
                    sprintf(name, "%s", config.tlm0_UNIT[i]);
                    strcat(rawInfo, name);
                }
                sendTelemetry_0(rawInfo, true);
                memset(rawInfo, 0, sizeof(rawInfo));
                sprintf(rawInfo, "EQNS.");
                for (int i = 0; i < 5; i++)
                {
                    if (i > 0)
                        strcat(rawInfo, ",");
                    if (fmod(config.tlm0_EQNS[i][0], 1) == 0)
                        sprintf(name, "%0.f", config.tlm0_EQNS[i][0]);
                    else
                        sprintf(name, "%.3f", config.tlm0_EQNS[i][0]);
                    strcat(rawInfo, name);
                    if (fmod(config.tlm0_EQNS[i][1], 1) == 0)
                        sprintf(name, ",%0.f", config.tlm0_EQNS[i][1]);
                    else
                        sprintf(name, ",%.3f", config.tlm0_EQNS[i][1]);
                    strcat(rawInfo, name);
                    if (fmod(config.tlm0_EQNS[i][2], 1) == 0)
                        sprintf(name, ",%0.f", config.tlm0_EQNS[i][2]);
                    else
                        sprintf(name, ",%.3f", config.tlm0_EQNS[i][2]);
                    strcat(rawInfo, name);
                }
                sendTelemetry_0(rawInfo, true);
                memset(rawInfo, 0, sizeof(rawInfo));
                sprintf(rawInfo, "BITS.");
                uint8_t b = 1;
                for (int i = 0; i < 8; i++)
                {
                    if (config.tlm0_BITS_Active & b)
                    {
                        strcat(rawInfo, "1");
                    }
                    else
                    {
                        strcat(rawInfo, "0");
                    }
                    b <<= 1;
                }
                strcat(rawInfo, ",");
                strcat(rawInfo, config.tlm0_comment);
                sendTelemetry_0(rawInfo, true);
            }

            if (systemTLM.TeleTimeout < millis())
            {
                systemTLM.TeleTimeout = millis() + (config.tlm0_data_interval * 1000);
                Sleep_Activate &= ~ACTIVATE_TELEMETRY;
                StandByTick = millis() + (5000);
                char rawTlm[100];
                if (systemTLM.Sequence > 999)
                    systemTLM.Sequence = 0;
                else
                    systemTLM.Sequence++;
                getTelemetry_0();
                sprintf(rawTlm, "T#%03d,%03d,%03d,%03d,%03d,%03d,", systemTLM.Sequence, systemTLM.A1, systemTLM.A2, systemTLM.A3, systemTLM.A4, systemTLM.A5);
                uint8_t b = 1;
                for (int i = 0; i < 8; i++)
                {
                    if (!((systemTLM.BITS & b) ^ (config.tlm0_BITS_Active & b)))
                    {
                        strcat(rawTlm, "1");
                    }
                    else
                    {
                        strcat(rawTlm, "0");
                    }
                    b <<= 1;
                }
                sendTelemetry_0(rawTlm, false);
            }
        }
    }
}

void taskAPRSPoll(void *pvParameters)
{
    // esp_task_wdt_config_t twdt_config = {
    //     .timeout_ms = 10000,                             // 10 seconds
    //     .idle_core_mask = (1 << portNUM_PROCESSORS) - 1, // Bitmask of all cores
    //     .trigger_panic = false,
    // };
    // esp_task_wdt_init(&twdt_config); // enable panic so ESP32 restarts
    // esp_task_wdt_add(taskAPRSPollHandle);
    for (;;)
    {
        vTaskDelay(10 / portTICK_PERIOD_MS);
        if (AFSKInitAct == true)
        {
            // esp_task_wdt_reset();
            if (APRS_poll())
            {
                // StandByTick += millis() + 10000;
                StandByTick = millis() + (config.pwr_stanby_delay * 1000);
                if (save_mode)
                    save_act = true;
            }
        }
    }
}

int mqttRetry = 0;
long wifiTTL = 0;

// WiFi connect timeout per AP. Increase when connecting takes longer.
const uint32_t connectTimeoutMs = 5000;
uint8_t APStationNum = 0;

#ifdef PPPOS
pppType pppStatus;
long int pppTimeout = 0;
#endif

IPAddress ap_ip(192, 168, 4, 1);
IPAddress ap_mask(255, 255, 255, 0);
IPAddress ap_leaseStart(192, 168, 4, 2);
IPAddress ap_dns(8, 8, 8, 8);

uint8_t wifiStatus = WL_DISCONNECTED;
bool vpnConnected = false;
bool wifiDisconnecting = false;
uint16_t wifiDisCount = 0;
unsigned long vpnTimeout = 0;
unsigned long mitiWifiTimeout = 0;

// WiFi current AP tracking for stable reconnection
String currentAPSSID = "";
String currentAPPass = "";
int8_t currentAPIndex = -1;
unsigned long lastReconnectAttempt = 0;
unsigned long lastAPCheck = 0;

// Set when the web UI saves new WiFi station settings, applied by taskNetwork
volatile bool wifiConfigChanged = false;
volatile unsigned long wifiConfigChangedTime = 0;

// Reconnect requests raised by the WiFi event handler and executed by
// taskNetwork, so WiFi.begin()/wifiConnection() never run inside the event
// callback (that races with the WiFi driver and can panic).
volatile bool wifiReconnectRequest = false;
volatile bool wifiFullReconnectRequest = false;

// Runtime-only flag: a hardware reset from the EN pin (reported as a power-on
// reset) forces the soft-AP on for this boot. It is deliberately kept outside
// Configuration so it can never be written back to the config file.
bool wifiForceAP = false;
// Deadline for dropping the forced AP when no client joins it (0 = no deadline).
static unsigned long wifiForceAPTimeout = 0;

uint8_t wifiModeEffective()
{
    return wifiForceAP ? (config.wifi_mode | WIFI_AP_FIX) : config.wifi_mode;
}

// Combined TX power with its unit (radio setting + external PA gain, capped at
// the PA output limit): "100 mW", "1000 mW" or "1.25 W" above 1000 mW.
String txPowerText(int powerDbm, int paDbm, int maxDbm)
{
    int totalDbm = powerDbm + paDbm;
    if (totalDbm > maxDbm)
        totalDbm = maxDbm;
    float mw = pow(10.0, totalDbm / 10.0);
    if (mw >= 1000.0f)
        return String(mw / 1000.0f, 2) + "W";
    //int dec = (mw < 10.0f) ? 2 : ((mw < 100.0f) ? 1 : 0);
    return String(mw, 0) + "mW";
}

// Combined TX power for display, e.g. "+30 dBm (1000 mW)".
String txPowerString(int powerDbm, int paDbm, int maxDbm)
{
    int totalDbm = powerDbm + paDbm;
    if (totalDbm > maxDbm)
        totalDbm = maxDbm;
    String str = (totalDbm >= 0) ? "+" : "";
    str += String(totalDbm);
    str += "dBm(";
    str += txPowerText(powerDbm, paDbm, maxDbm);
    str += ")";
    return str;
}

// Rebuild the WiFiMulti AP list from the current configuration
void wifiReloadAPList()
{
    wifiMulti.APlistClean();
    wifiMulti.setStrictMode(false);  // do not drop an AP that is not in the list
    wifiMulti.setAllowOpenAP(true);  // allow open networks from the list
    for (int i = 0; i < 5; i++)
    {
        if (config.wifi_sta[i].enable && config.wifi_sta[i].wifi_ssid[0] != 0)
        {
            wifiMulti.addAP(config.wifi_sta[i].wifi_ssid, config.wifi_sta[i].wifi_pass);
        }
    }
}

// Remember which configured station the current connection belongs to
void wifiTrackCurrentAP()
{
    currentAPSSID = "";
    currentAPPass = "";
    currentAPIndex = -1;
    if (!WiFi.isConnected())
        return;

    currentAPSSID = WiFi.SSID();
    for (int i = 0; i < 5; i++)
    {
        if (config.wifi_sta[i].enable &&
            strcmp(config.wifi_sta[i].wifi_ssid, currentAPSSID.c_str()) == 0)
        {
            currentAPIndex = i;
            currentAPPass = config.wifi_sta[i].wifi_pass;
            log_d("Connected to AP[%d]: %s", i, currentAPSSID.c_str());
            break;
        }
    }
}

// Request applying the saved WiFi settings at runtime (called from the web UI)
void wifiConfigApplyRequest()
{
    wifiConfigChangedTime = millis();
    wifiConfigChanged = true;
}

// Apply WiFi station/AP mode changes without rebooting
void wifiApplyConfig()
{
    log_d("Applying WiFi configuration");
    wifiReloadAPList();
    wifiDisCount = 0;
    wifiDisconnecting = false;
    lastReconnectAttempt = 0;
    mitiWifiTimeout = 0;

    uint8_t wifiMode = wifiModeEffective();
    if (wifiMode & WIFI_STA_FIX)
    {
        // Keep a working connection only if it still matches the saved settings
        bool keep = WiFi.isConnected() && currentAPIndex >= 0 &&
                    config.wifi_sta[currentAPIndex].enable &&
                    currentAPSSID == config.wifi_sta[currentAPIndex].wifi_ssid &&
                    currentAPPass == config.wifi_sta[currentAPIndex].wifi_pass;

        currentAPSSID = "";
        currentAPPass = "";
        currentAPIndex = -1;

        wifi_mode_t mode = (wifiMode & WIFI_AP_FIX) ? WIFI_MODE_APSTA : WIFI_MODE_STA;
        if (WiFi.getMode() != mode)
        {
            log_d("WiFi mode change %d -> %d", WiFi.getMode(), mode);
            WiFi.mode(mode);
        }

        if (WiFi.isConnected() && !keep)
        {
            log_d("WiFi station settings changed, reconnecting");
            WiFi.disconnect(false, false); // keep the radio (and soft-AP) up
        }
    }
    else
    {
        currentAPSSID = "";
        currentAPPass = "";
        currentAPIndex = -1;

        if (WiFi.isConnected())
        {
            log_d("WiFi station disabled, disconnecting");
            WiFi.disconnect(false, false); // keep the radio (and soft-AP) up
        }
        wifi_mode_t mode = (wifiMode & WIFI_AP_FIX) ? WIFI_MODE_AP : WIFI_MODE_NULL;
        if (WiFi.getMode() != mode)
            WiFi.mode(mode);
    }
}

void wifiConnection()
{
    WiFi.disconnect(true, true, 500);
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF); // Switch WiFi off

    wifiTTL = 0;
    delay(1000);
    uint8_t wifiMode = wifiModeEffective();
    if (wifiMode == WIFI_STA_FIX)
    { /**< WiFi station mode */
        WiFi.mode(WIFI_MODE_STA);
        // WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_FIX)
    { /**< WiFi soft-AP mode */
        WiFi.mode(WIFI_MODE_AP);
        // WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_STA_FIX)
    { /**< WiFi station + soft-AP mode */
        WiFi.mode(WIFI_MODE_APSTA);
        // WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else
    {
        WiFi.mode(WIFI_MODE_NULL);
    }
    wifiReloadAPList();
    WiFi.setHostname(config.host_name);
    if (wifiMulti.run() == WL_CONNECTED)
    {
        wifiDisCount = 0;
        pingTimeout = millis() + 60000;
        ntpTimer.restart(millis(), 2000);
        wifiTrackCurrentAP();
    }
}

void onEvent(arduino_event_id_t event, arduino_event_info_t info)
{
    // The firmware is restarting: ignore the disconnects caused by the shutdown
    // so no reconnect is queued against a dying WiFi driver.
    if (systemRebootPending)
        return;

    switch (event)
    {
#ifdef PPPOS
    case ARDUINO_EVENT_PPP_START:
        log_d("PPP Started");
        break;
    case ARDUINO_EVENT_PPP_CONNECTED:
        log_d("PPP Connected");
        if (!WiFi.isConnected())
        {
            if (config.vpn)
            {
                log_d("Setup Wireguard VPN by PPP!");
                vpnConnected = false;
                vpnTimeout = millis() + 3000;
            }

#ifdef MQTT
            if (config.en_mqtt)
            {
                if (!clientMQTT.connected())
                {
                    clientMQTT.disconnect();
                    clientMQTT.setServer(config.mqtt_host, config.mqtt_port);
                    clientMQTT.setCallback(mqtt_callback);
                }
                mqtt_reconnect();
            }
#endif
        }
        break;
    case ARDUINO_EVENT_PPP_GOT_IP:
        pppStatus.ip = info.got_ip.ip_info.ip.addr;
        pppStatus.gateway = info.got_ip.ip_info.gw.addr;
        pppStatus.netmask = info.got_ip.ip_info.netmask.addr;
        log_d("PPP Got IP");
        log_d("PPP IP: %s", IPAddress(pppStatus.ip).toString().c_str());
        log_d("PPP Gateway: %s", IPAddress(pppStatus.gateway).toString().c_str());
        log_d("PPP Subnet: %s", IPAddress(pppStatus.netmask).toString().c_str());
        WiFi.AP.enableNAPT(config.ppp_napt);
        break;
    case ARDUINO_EVENT_PPP_LOST_IP:
        log_d("PPP Lost IP");
        WiFi.AP.enableNAPT(false);
        pppTimeout = millis() + (60 * 1000);
        break;
    case ARDUINO_EVENT_PPP_DISCONNECTED:
        log_d("PPP Disconnected");
        WiFi.AP.enableNAPT(false);
        pppTimeout = millis() + (60 * 1000);
        break;
    case ARDUINO_EVENT_PPP_STOP:
        log_d("PPP Stopped");
        break;
#endif

    case ARDUINO_EVENT_WIFI_AP_START:
        log_d("AP Started");
        Serial.println(WiFi.AP);
        break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
        log_d("AP STA Connected");
        break;
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
        log_d("AP STA Disconnected");
        break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
        log_d("AP STA IP Assigned: ");
        log_d("%s", IPAddress(info.wifi_ap_staipassigned.ip.addr).toString().c_str());
        break;
    case ARDUINO_EVENT_WIFI_AP_PROBEREQRECVED:
        log_d("AP Probe Request Received");
        break;
    case ARDUINO_EVENT_WIFI_AP_STOP:
        log_d("AP Stopped, mode=%d", (int)WiFi.getMode());
        break;
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        wifiDisCount = 0;
        wifiDisconnecting = false;
        // String info = "WiFi Infor:";
        // info += "\nSSID: " + WiFi.SSID();
        // info += "\nRSSI: " + String(WiFi.RSSI()) + "dBm";
        // info += "\nIP: " + WiFi.localIP().toString();
        // info += "\nGW IP: " + WiFi.gatewayIP().toString();
        // info += "\nMAC: " + WiFi.macAddress();
        // lv_label_set_text(ui_txtSystemInfo, info.c_str());
        if (config.vpn)
        {
            log_d("Setup Wireguard VPN by WiFi!");
            vpnConnected = false;
            vpnTimeout = millis() + 3000;
        }
#ifdef MQTT
        if (config.en_mqtt)
        {
            if (!clientMQTT.connected())
            {
                clientMQTT.disconnect();
                clientMQTT.setServer(config.mqtt_host, config.mqtt_port);
                clientMQTT.setCallback(mqtt_callback);
            }
            mqtt_reconnect();
        }
#endif
        log_d("WiFi Connected");
        break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        log_d("WiFi Disconnected, reason=%d", info.wifi_sta_disconnected.reason);
        wifiDisCount++;

        // Only raise a request here. Calling WiFi.begin() or wifiConnection()
        // from the WiFi event task races with the driver and can panic (seen
        // when taskNetwork started its own reconnect at the same moment).
        if (millis() > lastReconnectAttempt + 5000) // 5 seconds between attempts
        {
            lastReconnectAttempt = millis();

            // Full reconnect only after multiple failed attempts (reduced from 30 to 10)
            if (wifiDisconnecting == false && wifiDisCount > 10)
            {
                wifiDisCount = 0;
                wifiDisconnecting = true;
                pingTimeout = millis() + 10000;
                log_d("Multiple disconnects - requesting full WiFi reconnection");
                wifiFullReconnectRequest = true;
            }
            else
            {
                log_d("WiFi reconnect requested");
                wifiReconnectRequest = true;
            }
#ifdef MQTT
            if (config.en_mqtt)
            {
                if (!clientMQTT.connected())
                {
                    clientMQTT.disconnect();
                    clientMQTT.setServer(config.mqtt_host, config.mqtt_port);
                    clientMQTT.setCallback(mqtt_callback);
                }
                mqtt_reconnect();
            }
#endif
#ifdef PPPOS
            if (config.vpn)
            {
                // if(PPP.connected()){
                vpnConnected = false;
                vpnTimeout = millis() + 1000;
                //}
            }
#endif
        }
        break;
    default:
        break;
    }
}

#ifdef PPPOS

void PPPOS_Start()
{
    static unsigned long lastStartMs = 0;
    if (config.ppp_enable)
    {
        // Never restart faster than every 30s: the modem needs time to settle
        // and hammering PPP.end()/begin() keeps the event task racing with the
        // netif teardown (which used to assert in on_ppp_notify_phase()).
        if (lastStartMs != 0 && (millis() - lastStartMs) < 30000)
        {
            log_d("PPP restart skipped, cooldown %lus left", (30000 - (millis() - lastStartMs)) / 1000);
            pppTimeout = millis() + (30 * 1000);
            return;
        }
        lastStartMs = millis();
        pppTimeout = millis() + (600 * 1000);
        log_d("Starting the modem. It might take a while!");
        PPP.end();
        pinMode(config.ppp_rst_gpio, OUTPUT);
        digitalWrite(config.ppp_rst_gpio, config.ppp_rst_active);
        delay(config.ppp_rst_delay);
        digitalWrite(config.ppp_rst_gpio, !config.ppp_rst_active);
        // pinMode(39, INPUT_PULLUP); // Set GPIO39 as input with pull-up resistor
        //  digitalWrite(39, HIGH); // Set GPIO39 to high to enable pull-up resistor
        delay(1000); // Wait for the modem to reset

        PPP.setApn(config.ppp_apn); // Set the APN for the modem
        if (config.ppp_pin[0] != 0)
            PPP.setPin(config.ppp_pin); // used by the library only if the SIM is PIN-locked
        PPP.setResetPin(config.ppp_rst_gpio, config.ppp_rst_active, config.ppp_rst_delay);
        PPP.setPins(config.ppp_tx_gpio, config.ppp_rx_gpio);
        log_d("PPP Modem Init...");
        log_d("Using UART %d as PPP interface", config.ppp_serial);
        if (config.ppp_serial > (SOC_UART_NUM-1))
        {
            log_d("Invalid UART number");
            return;
        }
        if (PPP.begin(PPP_MODEM_MODEL, config.ppp_serial, 115200))
        {
            log_d("PPP started successfully");
        }
        else
        {
            log_d("PPP failed to start");
            sprintf(pppStatus.manufacturer, "Not found modem");
            sprintf(pppStatus.model, "N/A");
            return;
        }

        // Configure the modem
        if (config.ppp_gnss)
        {
            Serial.println(PPP.cmd("AT+QGPSCFG=\"outport\",\"uartdebug\"", 10000)); // กำหนดให้ NMEA output ผ่านพอร์ต UART Debug
            Serial.println(PPP.cmd("AT+QGPSCFG=\"nmeasrc\",0", 10000));             // ปิดการดึง NMEA sentence ผ่าน AT+QGPSGNMEA
            Serial.println(PPP.cmd("AT+QGPSCFG=\"gpsnmeatype\",63", 10000));        // เปิดใช้งาน NMEA sentence ทั้งหมด (GGA, RMC, GSV, GSA, VTG, GLL)
            Serial.println(PPP.cmd("AT+QGPSCFG=\"gnssconfig\",1", 10000));          // เลือกใช้ระบบดาวเทียม GPS + BeiDou
            Serial.println(PPP.cmd("AT+QGPSCFG=\"autogps\",0", 10000));             // ปิดใช้งาน GNSS อัตโนมัติเมื่อโมดูลเริ่มทำงาน
            Serial.println(PPP.cmd("AT+QGPSCFG=\"apflash\",1", 10000));             // เปิดใช้งาน AP-Flash เพื่อการเริ่มต้นที่รวดเร็ว
            Serial.println(PPP.cmd("AT+QGPS=1", 10000));
        }

        
        // PPP.setUser(ppp_user);
        // PPP.setPass(ppp_pass);
        // PPP.setApn(config.ppp_apn);
        // PPP.setResetPin(config.ppp_rst_gpio, config.ppp_rst_active, config.ppp_rst_delay);
        // PPP.setPins(config.ppp_tx_gpio, config.ppp_rx_gpio, config.ppp_rts_gpio, config.ppp_cts_gpio, PPP_MODEM_FC);

        PPP.setBaudrate(config.ppp_serial_baudrate); // Set the baud rate for the modem
        PPP.cmd("AT+CTZU=1", 10000); // Enable automatic time zone update
        PPP.cmd("AT+QCFG=\"ledmode\",0", 10000);
        sprintf(pppStatus.manufacturer, "%s", PPP.cmd("AT+CGMI", 10000).c_str());
        sprintf(pppStatus.model, "%s", PPP.moduleName().c_str());
        sprintf(pppStatus.imei, "%s", PPP.IMEI().c_str());
        log_d("Manufacturer: %s", pppStatus.manufacturer);
        log_d("Model: %s", pppStatus.model);
        log_d("IMEI: %s", pppStatus.imei);

        // Verify that a usable SIM is present before bringing the PPP link up.
        // AT+CPIN? returns READY when the SIM is inserted and unlocked; right
        // after a modem reset it can briefly report "SIM busy", so retry for a
        // short while before giving up.
        String simState;
        bool simReady = false;
        bool pinTried = false;
        unsigned long simStart = millis();
        do
        {
            simState = PPP.cmd("AT+CPIN?", 5000);
            simReady = (simState.indexOf("READY") >= 0);
            if (simReady)
                break;
            if (!pinTried && (simState.indexOf("SIM PIN") >= 0) && config.ppp_pin[0] != 0)
            {
                pinTried = true;
                log_d("SIM PIN required, unlocking with configured PIN");
                PPP.cmd(String("AT+CPIN=\"") + String(config.ppp_pin) + "\"", 5000);
                delay(500);
                continue;
            }
            delay(1000);
        } while ((millis() - simStart) < 15000);

        log_d("SIM status: %s", simState.length() > 0 ? simState.c_str() : "no response");
        if (!simReady)
        {
            const char *simError = "No SIM";
            if (simState.indexOf("SIM PIN") >= 0)
                simError = "SIM PIN";
            else if (simState.indexOf("SIM PUK") >= 0)
                simError = "SIM PUK";
            else if (simState.length() > 0)
                simError = "SIM error";
            log_d("SIM not ready (%s), PPP connection skipped", simError);
            sprintf(pppStatus.imsi, "N/A");
            sprintf(pppStatus.oper, "%s", simError);
            pppStatus.rssi = -127;
            return;
        }

        bool attached = PPP.attached();
        if (!attached)
        {
            int i = 0;
            unsigned int s = millis();
            log_d("Waiting to connect to network");
            while (!attached && ((++i) < 30))
            {
                log_d(".");
                delay(100);
                attached = PPP.attached();
            }
            log_d("%ds", (millis() - s) / 1000.0);
            attached = PPP.attached();
        }

        log_d("Attached: %d", attached);
        log_d("State: %d", PPP.radioState());
        if (attached)
        {
            sprintf(pppStatus.oper, "%s", PPP.operatorName().c_str());
            sprintf(pppStatus.imsi, "%s", PPP.IMSI().c_str());
            log_d("IMSI: %s", pppStatus.imsi);
            int csq = PPP.RSSI();
            if (csq == 99 || csq < 0)
            {
                pppStatus.rssi = -127; // unknown / not detectable
            }
            else
            {
                // 3GPP TS 27.007: CSQ 0..31 -> -113..-51 dBm, 2 dBm per step
                pppStatus.rssi = -113 + (2 * csq);
            }
            log_d("Operator: %s", pppStatus.oper);
            log_d("CSQ raw: %d, RSSI: %d dBm", csq, pppStatus.rssi);
            PPP.started(); // Start the PPP connection
            //   if(PPP.sms("0984958488","Test SMS from ESP32")){
            //       log_d("SMS sent successfully!");
            //   } else {
            //       log_d("Failed to send SMS.");
            //   }
            int ber = PPP.BER();
            if (ber > 0)
            {
                log_d("BER: %i", ber);
                log_d("NetMode: %i", PPP.networkMode());
            }

            log_d("Switching to data mode...");
            PPP.mode(ESP_MODEM_MODE_DATA); // Data and Command mixed mode
            if (!PPP.waitStatusBits(ESP_NETIF_CONNECTED_BIT, 5000))
            {
                log_d("Failed to connect to internet!");
                PPP.mode(ESP_MODEM_MODE_COMMAND); // Switch back to command mode
            }
            else
            {
                log_d("Connected to internet!");
            }
        }
        else
        {
            log_d("Failed to connect to network!");
        }
    }
}
#endif

void taskNetwork(void *pvParameters)
{
    int c = 0;
    // char raw[500];
    log_d("Task Network has been start");
    manualWiFi = false;

    // Listen for modem events
    Network.onEvent(onEvent);

    // WiFi.onEvent(Wifi_connected,SYSTEM_EVENT_STA_CONNECTED);
    // WiFi.onEvent(Get_IPAddress, SYSTEM_EVENT_STA_GOT_IP);
    // WiFi.onEvent(Wifi_disconnected, SYSTEM_EVENT_STA_DISCONNECTED);

    uint8_t wifiMode = wifiModeEffective();
    if (wifiMode == WIFI_STA_FIX)
    {
        /**< WiFi station mode */
        WiFi.mode(WIFI_MODE_STA);
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_FIX)
    { /**< WiFi soft-AP mode */
        WiFi.mode(WIFI_MODE_AP);
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else if (wifiMode == WIFI_AP_STA_FIX)
    { /**< WiFi station + soft-AP mode */
        WiFi.mode(WIFI_MODE_APSTA);
        WiFi.setTxPower((wifi_power_t)config.wifi_power);
    }
    else
    {
        WiFi.mode(WIFI_MODE_NULL);
    }

    if (wifiMode & WIFI_STA_FIX)
    {
        manualWiFi = true;
        wifiConnection();
        wifiMulti.setStrictMode(false); // Default is true.  Library will disconnect and forget currently connected AP if it's not in the AP list.
        wifiMulti.setAllowOpenAP(true); // Default is false.  True adds open APs to the AP list.
    }

    if (wifiMode & WIFI_AP_FIX)
    {
        manualWiFi = true;
// กำหนดค่าการทำงานไวไฟเป็นแอสเซสพ้อย
// WiFi.softAP(config.wifi_ap_ssid, config.wifi_ap_pass); // Start HOTspot removing password will disable security
// WiFi.softAPConfig(local_IP, gateway, subnet);
#if (CORE_DEBUG_LEVEL > 0)
        log_d("Access point running. IP address: ");
        log_d("%s", WiFi.softAPIP().toString().c_str());
#endif
        // Start the Access Point
        WiFi.AP.begin();
        WiFi.AP.config(ap_ip, ap_ip, ap_mask, ap_leaseStart, ap_dns);
        WiFi.AP.create(config.wifi_ap_ssid, config.wifi_ap_pass);
        if (!WiFi.AP.waitStatusBits(ESP_NETIF_STARTED_BIT, 1000))
        {
            Serial.println("Failed to start AP!");
            // return;
        }
    }

    // A forced AP only waits one minute for a client, then the saved mode returns.
    if (wifiForceAP)
        wifiForceAPTimeout = millis() + 60000;

    // WiFi.setSleep(false);
    //  if (config.uart1_enable)
    //  {
    //      PPPOS_init(config.uart1_tx_gpio, config.uart1_rx_gpio, config.uart1_baudrate, 1, ppp_user, ppp_pass);
    //  }

    pingTimeout = millis() + 10000;
    unsigned long timeNetworkOld = millis();
    timeNetwork = 0;

#ifdef PPPOS
    //Initialize pppStatus
    memset(&pppStatus, 0, sizeof(pppType));
    strcpy(pppStatus.manufacturer, "N/A");
    strcpy(pppStatus.model, "N/A");
    strcpy(pppStatus.imei, "N/A");
    strcpy(pppStatus.imsi, "N/A");
    strcpy(pppStatus.oper, "N/A");
    pppStatus.rssi= -127;
    pppStatus.ip = 0;
    pppStatus.gateway = 0;
    PPPOS_Start(); // Start PPP connection if enabled
    pppTimeout = millis() + (600 * 1000);
#endif

#ifdef PPPOS
    if (config.ppp_enable || (wifiMode & WIFI_AP_STA_FIX))
#else
    if (wifiMode & WIFI_AP_STA_FIX)
#endif
        webService();
#ifdef BLUETOOTH
    bluetooth_init(); // Initialize Bluetooth if enabled
#endif

    ax25frame frame;
    char raw[300];
    for (;;)
    {
        unsigned long now = millis();
        timeNetwork = now - timeNetworkOld;
        timeNetworkOld = now;
        // wdtNetworkTimer = millis();
        // serviceHandle();
        timerNetwork = micros() - timerNetwork_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerNetwork_old = micros();

        // Revoke uplink even when the offline path skips the service loop.
        if (!config.igate_en || (!WiFi.isConnected()
#ifdef PPPOS
                                 && !PPP.connected()
#endif
                                 ))
            aprsClient.stop();

        // Apply WiFi settings saved from the web UI. A short delay lets the
        // HTTP response reach the browser before a possible reconnect.
        if (wifiConfigChanged && (millis() - wifiConfigChangedTime > 1500))
        {
            wifiConfigChanged = false;
            wifiApplyConfig();
        }

        // Execute WiFi reconnect requests raised by the WiFi event handler
        if (wifiFullReconnectRequest)
        {
            wifiFullReconnectRequest = false;
            wifiReconnectRequest = false;
            if (wifiModeEffective() & WIFI_STA_FIX)
            {
                log_d("Performing full WiFi reconnection");
                wifiConnection();
            }
        }
        else if (wifiReconnectRequest)
        {
            wifiReconnectRequest = false;
            if ((wifiModeEffective() & WIFI_STA_FIX) && !WiFi.isConnected() && !systemRebootPending)
            {
                // Give the driver a moment to finish tearing the old link down
                // before WiFi.begin() is called again; reconnecting immediately
                // from the disconnect event used to reset the chip.
                mitiWifiTimeout = millis() + 500;
            }
        }

#ifdef PPPOS
        if (config.ppp_enable)
        {
            if (!PPP.connected())
            {
                if (millis() > pppTimeout)
                {
                    log_d("PPP connection timeout!");
                    PPPOS_Start(); // Restart PPP connection
                    pppTimeout = millis() + (600 * 1000);
                }
            }
        }

        if (WiFi.isConnected() == true || WiFi.softAPgetStationNum() > 0 || PPP.connected())
#else
        if (WiFi.isConnected() == true || WiFi.softAPgetStationNum())
#endif
        {
            if (lastHeard_Flag && (millis() > lastHeardTimeout))
            {
                lastHeard_Flag = false;
                lastHeardTimeout = millis() + 1000;
                event_lastHeard(false);
            }
        }

        // Forced AP after a hardware reset: if no client joins within one
        // minute, fall back to the WiFi mode saved in the configuration.
        if (wifiForceAP && wifiForceAPTimeout != 0)
        {
            if (WiFi.softAPgetStationNum() > 0)
            {
                wifiForceAPTimeout = 0; // a client is using the recovery AP
                log_d("Forced WiFi AP: client connected, keeping AP for this boot");
            }
            else if ((long)(millis() - wifiForceAPTimeout) >= 0)
            {
                wifiForceAP = false;
                wifiForceAPTimeout = 0;
                log_d("Forced WiFi AP: no client within 60s, restoring configured WiFi mode");
                wifiApplyConfig();
            }
        }

        if (wifiModeEffective() & WIFI_AP_FIX)
        {
            APStationNum = WiFi.softAPgetStationNum();
            if (APStationNum > 0)
            {
// config.pwr_sleep_activate |= ACTIVATE_WIFI;
#ifdef PPPOS
                if ((WiFi.isConnected() == false) && (PPP.connected() == false))
#else
                if (WiFi.isConnected() == false)
#endif
                {
                    vTaskDelay(9 / portTICK_PERIOD_MS);
                    continue;
                }
            }
        }
        wifiStatus = WL_DISCONNECTED;
        if (wifiModeEffective() & WIFI_STA_FIX)
        {
            if (WiFi.isConnected() == false)
            {
                if (millis() > mitiWifiTimeout)
                {
                    mitiWifiTimeout = millis() + 30000;
                    log_d("WiFi Check Connection! mode=%d status=%d heap=%u",
                          (int)WiFi.getMode(), (int)WiFi.status(), (unsigned int)ESP.getFreeHeap());

                    if (!(WiFi.getMode() & WIFI_MODE_STA))
                    {
                        // The station interface was stopped (mode change or WiFi
                        // switched off). Poking WiFi.begin() into a stopped driver
                        // can reset the chip, so rebuild the interface instead.
                        log_d("WiFi station interface is down, full reconnect");
                        wifiConnection();
                        wifiStatus = WiFi.isConnected() ? WL_CONNECTED : WL_DISCONNECTED;
                    }
                    else if (currentAPIndex >= 0 && currentAPIndex < 5 && config.wifi_sta[currentAPIndex].enable && config.wifi_sta[currentAPIndex].wifi_ssid[0] != 0)
                    {
                        log_d("Reconnecting to current AP: %s", config.wifi_sta[currentAPIndex].wifi_ssid);
                        wifiStatus = WiFi.begin(
                            config.wifi_sta[currentAPIndex].wifi_ssid,
                            config.wifi_sta[currentAPIndex].wifi_pass
                        );
                    }
                    else
                    {
                        // Fallback to wifiMulti only if no current AP or current AP is disabled
                        log_d("Using wifiMulti to find available AP");
                        wifiStatus = wifiMulti.run();
                    }
                    vTaskDelay(2000 / portTICK_PERIOD_MS);
                }
            }
            else
            {
                wifiStatus = WL_CONNECTED;
                if (currentAPIndex < 0 && (millis() - lastAPCheck > 5000))
                {
                    lastAPCheck = millis();
                    wifiTrackCurrentAP();
                }
            }
        }
#ifdef PPPOS
        if ((wifiStatus == WL_CONNECTED) || (PPP.connected()))
#else
        if ((wifiStatus == WL_CONNECTED))
#endif
        {
            // config.pwr_sleep_activate |= ACTIVATE_WIFI;
            const uint32_t ntpNowMs = millis();
            if (ntpTimer.due(ntpNowMs))
            {
                ntpTimer.restart(ntpNowMs, 86400000);
// setSyncProvider(getNtpTime);
#if (CORE_DEBUG_LEVEL > 0)
                log_d("Contacting Time Server\n");
#endif
                configTime(3600 * config.timeZone, 0, config.ntp_host,"44.63.31.199");
                vTaskDelay(1000 / portTICK_PERIOD_MS);
                struct tm tmstruct;
                if (getLocalTime(&tmstruct, 3000))
                {
                    time_t systemTime;
                    time(&systemTime);
                    setTime(systemTime);
#ifdef PCF85063
                    pcf85063SaveSystemTime();
#endif
                    if (systemUptime == 0)
                    {
                        systemUptime = time(NULL);
                    }
                    pingTimeout = millis() + 2000;
                    if (config.vpn)
                    {
                        log_d("Setup Wireguard Setup!");
                        vpnTimeout = millis() + 10000;
                        if (!wireguard_active())
                        {
                            log_d("Setup Wireguard VPN!");
                            if (WiFi.isConnected())
                            {
                                wireguard_setup(NULL);
                                vpnConnected = true;
                            }
                            else
                            {
#ifdef PPPOS
                                if (PPP.connected())
                                {

                                    wireguard_setup((netif *)PPP.netif());
                                    vpnConnected = true;
                                }
#endif
                            }
                        }
                    }
                }
                else
                {
                    ntpTimer.restart(millis(), 5000);
                }
            }

            if (millis() > vpnTimeout && !vpnConnected && config.vpn)
            {
                vpnTimeout = millis() + 10000;
                log_d("RENEW Device Wireguard VPN!");
                wireguard_change_device();
                vpnConnected = true;
            }

            {
                const auto event = aprsClient.poll(raw);
                if (event != AprsIsSession::Event::None)
                {
                    pingTimeout = millis() + 300000;
                    if (event == AprsIsSession::Event::Verified && config.igate_bcn)
                        iGatetickInterval = millis() + 10000;
                    if (event == AprsIsSession::Event::Packet)
                    {
                        const size_t rawSize = strlen(raw);
                        log_d("INET: %s\n", raw);
                        if (ax25_encode(frame, raw, rawSize) > 0)
                        {
                            if (frame.header[1].ssidChar == true)
                            {
                                log_d("INET_INFO: Invalid AX.25 frame, missing SSID bit in header[1]");
                                continue;
                            }
                            status.allCount++;
                            status.isCount++;
                            char srcCall[15];
                            memset(srcCall, 0, sizeof(srcCall));
                            uint8_t srcSSID = (uint8_t)frame.header[1].ssid & 0x1F; // Get SSID (lower 5 bits)
                            srcSSID >>= 1;                                          // SSID is shifted right by 1 bit in AX.25 header
                            if (srcSSID == 0)
                                sprintf(srcCall, "%s", frame.header[1].addr);
                            else
                                sprintf(srcCall, "%s-%d", frame.header[1].addr, srcSSID);

                            uint16_t type = pkgType(&frame.data[0]);
                            if (type & FILTER_MESSAGE)
                            {
                                handleIncomingAPRS(String(raw));
                            }
                            int idx = pkgListUpdate(srcCall, raw, type, 1);
#if defined OLED || defined ST7735_160x80
                            if (idx >= 0 && config.rx_display && config.dispINET && (type & config.dispFilter))
                                pushRxDisp(raw, rawSize);
#endif
                            // Keep the operator's packet filter and the primary RF route.
                            if (config.inet2rf && (type & config.inet2rfFilter) && config.rf_en &&
                                (config.rf_mode == RF_MODE_LoRa || config.rf_mode == RF_MODE_G3RUH ||
                                 config.rf_mode == RF_MODE_GFSK))
                            {
                                // History and display have consumed the original Internet line.
                                const size_t length = formatIgateDownlink(raw, rawSize, sizeof(frame.data),
                                                                          config.igate_mycall, config.igate_ssid);
                                if (length && length < sizeof(txQueueType::Info) &&
                                    pkgTxPush(raw, length, 0, RF_CHANNEL))
                                {
#if defined OLED || defined ST7735_160x80
                                    char sts[50];
                                    snprintf(sts, sizeof(sts), "--SRC CALL--\n%s\n", srcCall);
                                    pushTxDisp(TXCH_3PTY, "TX INET->RF", sts);
#endif
                                    status.inet2rf++;
                                    log_d("INET2RF: %s\n", raw);
                                }
                            }
                        }
                    }
                }
            }

#ifdef MQTT
            if (config.en_mqtt)
            {
                if (!clientMQTT.connected())
                {
                    mqtt_reconnect();
                }
                else
                {
                    clientMQTT.loop();
                }
            }
#endif

            if (millis() > pingTimeout)
            {
                bool wifiFlag=0,pppFlag=0;
                pingTimeout = millis() + 600000;
                if (wifiModeEffective() & WIFI_STA_FIX)
                {
                    log_d("Ping WiFi to %s\n", WiFi.gatewayIP().toString().c_str());
                    IPAddress wifiIP;
                    wifiIP.fromString(String(WiFi.gatewayIP().toString()));
                    if (ping_start(wifiIP, 2, 0, 0, 10) == true)
                    {
                        wifiFlag=1;
                        log_d("Ping WiFi GW Success!!\n");
                    }
                    else
                    {
                        wifiFlag=0;
                        log_d("Ping WiFi Fail!\n");
                        wifiConnection();
                    }
                }
// if (config.vpn)
// {
//     if (!wireguard_active())
//     {
//         log_d("Reconnection Wireguard VPN!");
//         wireguard_remove();
//         delay(1000);
//         if(WiFi.isConnected()){
//                 wireguard_setup(NULL);
//             }else{
//                 if(PPP.connected()){
//                     wireguard_setup((netif *)PPP.netif());
//                 }
//             }
//     }
//     IPAddress vpnIP;
//     vpnIP.fromString(String(config.wg_local_address));
//     log_d("Ping VPN to %s", vpnIP.toString().c_str());
//     if (ping_start(vpnIP, 2, 0, 0, 10) == true)
//     {
//         log_d("VPN Ping Success!");
//     }
//     else
//     {
//         log_d("VPN Ping Fail!");
//         wireguard_remove();
//         delay(1000);
//         wireguard_setup(NULL);

//     }
// }
#ifdef PPPOS
                if (config.ppp_enable)
                {
                    if (PPP.connected())
                    {
                        // IPAddress pppIP(pppStatus.ip);
                        log_d("Ping PPP to %s", PPP.localIP().toString().c_str());
                        if ((PPP.linkUp() == true) && (ping_start(PPP.localIP(), 2, 0, 0, 30) == true))
                        {
                            pppFlag=1;
                            log_d("PPP Ping Success!!");
                        }
                        else
                        {
                            pppFlag=0;
                            log_d("PPP Ping Fail!");
                            PPPOS_Start();
                            pppTimeout = millis() + (600 * 1000);
                        }
                    }
                }
                IPAddress googleIP;
                googleIP.fromString("8.8.8.8");
                if (ping_start(googleIP, 2, 0, 0, 10) == true)
                {
                    log_d("Ping Google Success!!\n");
                }
                else
                {
                    log_d("Ping Google Fail!\n");
                    if(wifiFlag==1)
                    {
                        wifiConnection();
                    }
                    if(pppFlag==1)
                    {
                        PPPOS_Start();
                        pppTimeout = millis() + (600 * 1000);
                    }
                }
#endif
            }
        }
    } // for loop
}

#include "display/display.inc"
