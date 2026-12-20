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
#include <memory>
#include <atomic>
#include "app/task_mutex.h"
#include <esp_task_wdt.h>
#include "main.h"
#include "app/diag.h"
#include "app/tasks.h"
#include "commands/bt.h"
#include "board/pmu_pins.h"
#include "board/power_state.h"
#include "aprs/packet_type.h"
#include "aprs/encoding.h"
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
#include "config_paths.h"
#include "config_persistence.h"
#include "network/ntp.h"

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

#include "network/link.inc"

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

RTC_DATA_ATTR bool gps_mode;
RTC_DATA_ATTR bool pwr_status = 0;

boolean KISS = false;
bool aprsUpdate = false;

long timeSleep = 0;

boolean gotPacket = false;
AX25Msg incomingPacket;


long timeNetwork, timeAprs, timeGui;

long autoResetTimeout = 0;

#include "display/queue.inc"

statusType status;
// RTC_DATA_ATTR igateTLMType igateTLM;
RTC_DATA_ATTR dataTLMType systemTLM;

#include "aprs/tx.inc"

RTC_DATA_ATTR double LastLat, LastLng;
RTC_DATA_ATTR time_t lastTimeStamp;
RTC_DATA_ATTR uint32_t COUNTER0_RAW;
RTC_DATA_ATTR uint32_t COUNTER1_RAW;

extern msgType *msgQueue;

extern RTC_DATA_ATTR uint8_t digiCount;

String RF_VERSION;

// Preserve startup order for the non-trivial Configuration initializer.
Configuration config;

// setup() allocates both history tables. Keep the RTC declarations together.
RTC_DATA_ATTR pkgListType *pkgList;
RTC_DATA_ATTR TelemetryType *Telemetry;

RTC_DATA_ATTR float VBat;
RTC_DATA_ATTR bool VBat_Flag = false;
RTC_DATA_ATTR float TempNTC;
bool VbatRead = true;

#include "storage/sd.inc"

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

#include "board/pwr.inc"

#include "aprs/beacon.inc"

#include "gnss/time.inc"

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

#include "storage/log.inc"

static MillisTimer ntpTimer;
unsigned long pingTimeout;

const char *lastTitle = "LAST HEARD";

#include "aprs/telemetry_store.inc"
#include "aprs/list.inc"
#include "aprs/rx.inc"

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

#include "aprs/raw.inc"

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
    // RF polling, serial and Bluetooth KISS enqueue validated raw bodies.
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
    // IDF can register PSRAM with the heap before Arduino setup runs.
#if defined(BOARD_HAS_PSRAM) && !(CONFIG_SPIRAM_BOOT_INIT && (CONFIG_SPIRAM_USE_CAPS_ALLOC || CONFIG_SPIRAM_USE_MALLOC))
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

    if (!loadConfiguration(fw::config_paths::primaryFile, config))
    {
        log_d("Factory Default");
        defaultConfig();
        saveConfiguration(fw::config_paths::primaryFile, config);
    }
    if (!fw::settings::initialize())
        log_e("Configuration persistence unavailable");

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
        if (xTaskCreatePinnedToCore(
            taskSerial,        /* Function to implement the task */
            "taskSerial",      /* Name of the task */
            STACK_TASK_SERIAL, /* Stack size in byte (ESP-IDF) */
            NULL,              /* Task input parameter */
            6,                 /* Priority of the task */
            &taskSerialHandle, /* Task handle. */
            0) != pdPASS)      /* Core where the task should run */
        {
            taskSerialHandle = nullptr;
            log_e("Failed to create serial task");
        }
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

#include "aprs/comp.inc"
#include "network/mqtt.inc"

#include "aprs/position.inc"
#include "aprs/status.inc"
#include "aprs/weather_report.inc"
#include "board/led.inc"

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
std::atomic<bool> manualWiFi{false};
// Only taskNetwork publishes a safe point, after all per-iteration guards
// and buffers have been released. Only loop() can suspend or delete it.
static std::atomic<bool> networkIdle{false};
uint8_t heapCount = 0;

// Raised just before the firmware restarts itself. WiFi events and the network
// task stop touching the driver while the shutdown is in progress.
volatile bool systemRebootPending = false;

// Every self-initiated restart goes through here so the reason is visible in
// the log: esp_restart() itself prints nothing at the configured log level, so
// a bare esp_restart() looks like a random reboot.
void systemRestart(const char *reason)
{
    fw::settings::pauseForShutdown();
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

void loop()
{
    fw::settings::service();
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
        fw::settings::service();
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
    fw::settings::service();
    flash_morse_text(morse, strlen(morse));
    fw::settings::service();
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
                    fw::settings::service();
                    delay(100);
                }
            }
            else if (curTab == 4) // System display
            {
                msgBox("POWER OFF");
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    fw::settings::service();
                    delay(100);
                }
                fw::settings::pauseForShutdown();
                PowerOff();
                esp_deep_sleep_start();
            }
            else if (curTab == 6) // Wifi display
            {
                {
                    const fw::settings::Pause pause;
                    if (!pause || !taskNetworkHandle || !networkIdle.exchange(false))
                        msgBox("WiFi BUSY");
                    else if (manualWiFi)
                    {
                        manualWiFi = false;
                        msgBox("WiFi OFF");
                        vTaskSuspend(taskNetworkHandle);
                        networkIdle = true;
                        WiFi.disconnect(true); // Disconnect from the network
                        WiFi.persistent(false);
                        WiFi.mode(WIFI_OFF); // Switch WiFi off
                    }
                    else
                    {
                        manualWiFi = true;
                        msgBox("WiFi ON");
                        networkIdle = true;
                        vTaskResume(taskNetworkHandle);
                    }
                }
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    fw::settings::service();
                    delay(100);
                }
            }
            else if (curTab == 1) // Status display
            {
                msgBox("MANUAL TX");
                while (digitalRead(BOOT_PIN) == LOW)
                {
                    fw::settings::service();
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
                    const unsigned long displayStart = millis();
                    while (millis() - displayStart < 1000)
                    {
                        fw::settings::service();
                        delay(100);
                    }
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
        fw::settings::service();
        checkSDCard(); // ตรวจสอบการเสียบ/ถอด SD Card อัตโนมัติ
        fw::settings::service();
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
                        const fw::settings::Pause pause;
                        if (!pause)
                        {
                            save_act = true;
                            return;
                        }
                        if (taskNetworkHandle && !networkIdle.exchange(false))
                        {
                            save_act = true;
                            return;
                        }
                        if (!aprsClient.stopNetworkTask(taskNetworkHandle))
                        {
                            networkIdle = taskNetworkHandle != nullptr;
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
                    const fw::settings::Pause pause;
                    if (!pause)
                        return;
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

#include "network/send.inc"

#include "aprs/telemetry.inc"
#include "aprs/path.inc"

#include "gnss/task.inc"

void taskSerial(void *pvParameters)
{
    static KissParser serialKiss;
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
        timerSerial = micros() - timerSerial_old;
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
                        serialKiss.feed((uint8_t)c);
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
#ifdef BLUETOOTH
    static KissParser bluetoothKiss;
#endif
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
    // Only taskAPRS owns this scratch line. Queues and history keep their own copies.
    String tnc2;
    if (!tnc2.reserve(fw::aprs::tnc2Capacity))
        log_w("TNC2 reserve failed, growing the buffer on demand");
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
                        bluetoothKiss.feed((uint8_t)NuSerial.read());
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
                    bluetoothKiss.feed((uint8_t)SerialBT.read());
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
            prepareRxMessage(incomingPacket, inPkg);
            const rfRxInfoType rxInfo = inPkg.rf;
            // A short frame may still be valid for KISS or RF forwarding.
            const bool hasTnc2 = packet2Raw(tnc2, incomingPacket) > 0;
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
                        const size_t sz = kiss_wrapper(pkg, inPkg.body);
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
                    else if (hasTnc2 && config.ext_tnc_mode == 2)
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
                if (hasTnc2 && (config.bt_mode == 1 || config.bt_mode == 3))
                {
                    const auto *bytes = reinterpret_cast<const uint8_t *>(tnc2.c_str());
#if defined(CONFIG_IDF_TARGET_ESP32) && !defined(CONFIG_IDF_TARGET_ESP32C6)
                    SerialBT.write(bytes, tnc2.length());
#else
                    if (NuSerial.isConnected())
                    {
                        NuSerial.write(bytes, tnc2.length());
                    }
#endif
                }
                else if (config.bt_mode == 2)
                { // KISS
                    uint8_t pkg[KISS_MAX_PACKET_LEN];
                    const size_t sz = kiss_wrapper(pkg, inPkg.body);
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
            if (hasTnc2 && config.en_mqtt && clientMQTT.connected() && (config.mqtt_topic_flag & MQTT_TOPIC_TNC))
            {
                log_d("Publish MQTT Topic: %s Payload: %s", config.mqtt_topic, tnc2.c_str());
                clientMQTT.publish(config.mqtt_topic, tnc2.c_str());
            }
#endif

            if (hasTnc2)
            {
                log_d("RX: %s", tnc2.c_str());
                const uint16_t type = pkgType(reinterpret_cast<const char *>(incomingPacket.info));
                if (!(type & FILTER_THIRDPARTY))
                {
                    char call[11];
                    if (incomingPacket.src.ssid > 0)
                        snprintf(call, sizeof(call), "%s-%d", incomingPacket.src.call, incomingPacket.src.ssid);
                    else
                        snprintf(call, sizeof(call), "%s", incomingPacket.src.call);

                    const int idx = pkgListUpdate(call, tnc2.c_str(), type, 0, &rxInfo);
#if defined OLED || defined ST7735_160x80
                    if (idx >= 0 && config.rx_display && config.dispRF && (type & config.dispFilter))
                        pushRxDisp(tnc2.c_str(), tnc2.length());
#endif
                }
                if (config.msg_enable && (type & FILTER_MESSAGE))
                    handleIncomingAPRS(tnc2);

                handle_ws(tnc2, rxInfo, rxInfo.rfch != 0);
            }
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

                        // The receive consumers have finished. Format the updated path in place.
                        const int length = packet2Raw(tnc2, incomingPacket);
                        if (length > 0 && pkgTxPush(tnc2.c_str(), length, digiDelay, RF_CHANNEL, &key))
                        {
                            log_d("DIGI_REPEAT: %s", tnc2.c_str());
                            log_d("DIGI delay=%d ms.", digiDelay);
                            status.digiCount++;
#if defined OLED || defined ST7735_160x80
                            sprintf(sts, "--src call--\n%s\nDelay: %dms.", incomingPacket.src.call, digiDelay);
                            pushTxDisp(TXCH_DIGI, "DIGI REPEAT", sts);
#endif
                        }
                        else if (tnc2.length() < sizeof(txQueue[0].Info))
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

#include "network/wifi.inc"

#include "network/ppp.inc"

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
        networkIdle = true;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        while (!networkIdle.exchange(false))
            vTaskDelay(1);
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
            if (takeLastHeard(millis()))
                event_lastHeard(false);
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
                fw::network::applyConfiguredNtp(true);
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
