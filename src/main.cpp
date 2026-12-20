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
#include "app/maintenance.h"
#include "app/diag.h"
#include "app/packet_storage.h"
#include "app/input.h"
#include "app/tasks.h"
#include "app/power_lifecycle.h"
#include "commands/bt.h"
#include "board/power_state.h"
#include "board/battery.h"
#include "board/i2c.h"
#include "board/boot.h"
#include "aprs/packet_type.h"
#include "aprs/history_storage.h"
#include "aprs/rx_internal.h"
#include "aprs/tx_internal.h"
#include <LibAPRSesp.h>
#include <limits.h>
#include <KISS.h>
#include "webservice.h"
#include <WiFiUdp.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClient.h>
#include <NetworkUdp.h>
#include "cppQueue.h"
#include "digirepeater.h"
#include "igate.h"
#include "message.h"
#include "wireguardif.h"
#include "wireguard.h"
#include "driver/pcnt.h"

#include "driver/adc.h"
#include "esp_adc_cal.h"
#include <TinyGPS++.h>
#include <pbuf.h>
#include <parse_aprs.h>

#include "wireguard_vpn.h"

#include <WiFiClientSecure.h>

#include <SoftwareSerial.h>

#include <ModbusMaster.h>

#include "handleATCommand.h"
#include "config_persistence.h"
#include "network/aprs_is.h"
#include "network/link.h"
#include "network/wifi.h"
#include "network/ppp.h"
#include "network/wifi_state.h"
#include "network/mqtt.h"
#include "aprs/beacon.h"

#include "sensor.h"
#include "storage/log.h"
#include "storage/sd.h"
#include "board/power.h"
#include "board/led.h"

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


// #if !defined(CONFIG_IDF_TARGET_ESP32C3) && !defined(CONFIG_IDF_TARGET_ESP32C6)

#include "board/pmu.h"

#ifdef T_BEAM_S3_SUPREME
XPowersAXP2101 PMU;
#elif defined(T_BEAM_S3_BPF)
XPowersAXP2101 PMU;
#endif

#ifdef NAWS4
XPowersAXP152 PMU;
#endif

#ifdef TTGO_T_Beam_V1_2
XPowersAXP2101 PMU;
#endif

// #define EEPROM_SIZE 4096

#ifdef APRS_LORA_DONGLE
#define PIXELS_PIN 45
#elif BV5DJ_BOARD
#define PIXELS_PIN 12
#endif

#include "board/led_pins.h"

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

#include "display/driver.h"
#include "display/queue_internal.h"
#include "display/runtime.h"

#ifdef OLED
#ifdef SH1106
Adafruit_SH1106 display(OLED_RESET);
#else
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
#endif
#endif

#if defined(ST7735_160x80) || defined(NV3022B3)
// SPIClass hspi;
Adafruit_miniTFTWing ss;
SPIClass TFT_SPI(HSPI);
GFXBuffer_t display = GFXBuffer_t(SCREEN_HEIGHT, SCREEN_WIDTH, display_t(&TFT_SPI, ST7735_CS_Pin, ST7735_DC_Pin, ST7735_REST_Pin));
#endif

struct pbuf_t aprs;
ParseAPRS aprsParse;

// Preserve the APRS-IS client constructor order in the application.
fw::network::AprsIsLink fw::network::aprsClient;
using fw::network::aprsClient;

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

#include "board/boot_pin.h"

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


long timeGui;


#if defined OLED || defined ST7735_160x80
cppQueue queTxDisp(sizeof(txDisp), 5, IMPLEMENTATION); // Instantiate queue
#endif

statusType status;
// RTC_DATA_ATTR igateTLMType igateTLM;
RTC_DATA_ATTR dataTLMType systemTLM;

txQueueType *txQueue;
static StaticSemaphore_t txQueueLock;
const SemaphoreHandle_t txQueueMutex = xSemaphoreCreateMutexStatic(&txQueueLock);

DigiHistory digiHistory;

RTC_DATA_ATTR double LastLat, LastLng;
RTC_DATA_ATTR time_t lastTimeStamp;
RTC_DATA_ATTR uint32_t COUNTER0_RAW;
RTC_DATA_ATTR uint32_t COUNTER1_RAW;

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

RTC_NOINIT_ATTR uint16_t TLM_SEQ;
RTC_NOINIT_ATTR uint16_t IGATE_TLM_SEQ;
RTC_NOINIT_ATTR uint16_t DIGI_TLM_SEQ;

TaskHandle_t taskNetworkHandle;
TaskHandle_t taskAPRSHandle;
TaskHandle_t taskAPRSPollHandle;
TaskHandle_t taskSerialHandle;
TaskHandle_t taskGPSHandle;
TaskHandle_t taskSensorHandle = nullptr;

unsigned long timerNetwork;
unsigned long timerAPRS;
unsigned long timerSerial;

unsigned long timeLEDoff = 500, timeLEDon = 10;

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

char EVENT_TX_POSITION = 0;
unsigned char SB_SPEED = 0, SB_SPEED_OLD = 0;
int16_t SB_HEADING = 0;
uint16_t tx_interval = 0, igate_tx_interval, digi_tx_interval; // How often we transmit, in seconds
unsigned int tx_counter, igate_tx_counter, digi_tx_counter;    // Incremented every second
int16_t last_heading = 0;                                     // Reference course in degrees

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

const char *lastTitle = "LAST HEARD";

fw::TaskMutex fw::aprs::historyMutex;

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

long oledSleepTimeout = 0;
bool showDisp = false;
RTC_DATA_ATTR uint8_t curTab;

// 3 seconds WDT
#define WDT_TIMEOUT 30

bool AFSKInitAct = false;
void setup()
{
    initRxQueue();

    i2c0_mutex = xSemaphoreCreateMutex();
    i2c1_mutex = xSemaphoreCreateMutex();
#if defined OLED || defined ST7735_160x80
    initDisplayQueue();
#endif

    int BootReason = esp_reset_reason();
    allocatePacketStorage();
    initEarlyHardware();
    loadBootConfiguration();

    // A hardware reset from the EN pin is reported as a power-on reset. Force
    // the soft-AP on for this boot only so the device stays reachable, while
    // keeping the saved WiFi settings untouched (the flag is never saved).
    wifiForceAP = (BootReason == ESP_RST_POWERON || BootReason == ESP_RST_EXT);
    if (wifiForceAP)
        log_d("Hardware reset detected: WiFi AP forced on for this boot");

    initPrimaryI2c();
    Sleep_Activate = config.pwr_sleep_activate;
    PowerOn();

#ifdef SDCARD
    initSdCard();
#endif
    logBootDiagnostics();
#ifdef STRIP_PIN
    strip.begin();
    LED_Status(200, 200, 200);
#endif

#ifdef PCF85063
    restoreRtcClock();
#endif
    pinMode(BOOT_PIN, INPUT_PULLUP);

#ifdef PPPOS
    reservePppUart();
#endif
#ifdef STRIP_PIN
    LED_Status(0, 0, 0);
#endif
#if defined(BUOY) || defined(BV5DJ_BOARD)
    initBoardPins();
#endif
    initSecondaryI2c();

    initBootDisplay(BootReason);
    checkFactoryResetButton(BootReason);
    initUarts();
    initModbus();
    log_d("Free heap: %d", ESP.getHeapSize());
    finishBootDisplay();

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
    sendGnssBootCommand();
    StandByTick = millis() + (config.pwr_stanby_delay * 1000);

    startBootTasks();

    pinMode(BOOT_PIN, INPUT_PULLUP);
    // esp_task_wdt_add(taskAPRSPollHandle);
    //  esp_task_wdt_add(NULL);
    //  esp_task_wdt_status(NULL);
#ifdef APRS_LORA_HT
    attachInterrupt(ROTARY_ENCODER_A_PIN, doEncoder, CHANGE);
    attachInterrupt(ROTARY_ENCODER_B_PIN, doEncoder, CHANGE);
#endif

    initMaintenanceTimers();

    if (config.gnss_enable)
        curTab = 0;
    else
        curTab = 6;
#ifdef APRS_LORA_HT
    encoder0PosPrev = encoder0Pos = curTab;
#endif
}

int pkgCount = 0;

#ifdef MQTT
// Preserve the MQTT client constructor order in the application.
WiFiClient espClient;
PubSubClient clientMQTT(espClient);
#endif

int timeHalfSec = 0;

unsigned long timeSec;

long int sleep_timer = 0;
bool save_mode = false;
bool save_act = false;
std::atomic<bool> manualWiFi{false};
// Only taskNetwork publishes a safe point, after all per-iteration guards
// and buffers have been released. Only loop() can suspend or delete it.
std::atomic<bool> networkIdle{false};

// Raised just before the firmware restarts itself. WiFi events and the network
// task stop touching the driver while the shutdown is in progress.
volatile bool systemRebootPending = false;

void loop()
{
    fw::settings::service();
    serviceMaintenance();
#ifdef BUOY
    serviceBuoyHeartbeat();
#endif
    vTaskDelay(10 / portTICK_PERIOD_MS);
#ifndef BUOY
    serviceInput();
#endif
#if defined OLED || defined ST7735_160x80
    serviceDisplay();
#endif
#ifdef SDCARD
    fw::settings::service();
    checkSDCard(); // Check for SD card insertion/removal automatically.
    fw::settings::service();
#endif
    servicePowerLifecycle();
}

RTC_DATA_ATTR statusType statOld;

// Preserve the GNSS client constructor order in the application.
WiFiClient gnssClient;

unsigned long iGatetickInterval;
bool initInterval = true;

// Preserve the AP address and String constructor order in the application.
IPAddress ap_ip(192, 168, 4, 1);
IPAddress ap_mask(255, 255, 255, 0);
IPAddress ap_leaseStart(192, 168, 4, 2);
IPAddress ap_dns(8, 8, 8, 8);
String currentAPSSID = "";
String currentAPPass = "";
