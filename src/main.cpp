/*
 Name:		ESP32APRS LoRa
 Created:	1-Feb-2024
 Author:	HS5TQA/Atten
 Support APRS-IS: host:aprs.dprns.com port:14580
 Support APRS-CB: host:aprs.dprns.com port:24580
 Support IS monitor: http://aprs.dprns.com:14501
*/

#include <Arduino.h>
#include "main.h"
#include "app/diag.h"
#include "app/encoder.h"
#include "app/input.h"
#include "app/log_lines.h"
#include "app/maintenance.h"
#include "app/packet_storage.h"
#include "app/power_activity.h"
#include "app/power_lifecycle.h"
#include "app/tasks.h"
#include "board/adc.h"
#include "board/battery.h"
#include "board/boot.h"
#include "board/boot_pin.h"
#include "board/digital_input.h"
#include "board/gpio_isr.h"
#include "board/i2c.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/profile.h"
#include "board/tsens.h"
#include "bus/i2c.h"
#include "config/serial_settings.h"
#include "config_persistence.h"
#include "display/runtime.h"
#include "network/ppp_uart.h"
#include "network/wifi.h"
#include "position/gnss.h"
#include "product_parts.h"
#include "sensor.h"
#include "sensors/snapshot.h"

void setup()
{
    initRxQueue();

    if (!fw::bus::initializeI2cOwners())
        log_e("I2C owner initialization failed");

    int BootReason = esp_reset_reason();
    allocatePacketStorage();
    countLostInSleep();
    initEarlyHardware();
    loadBootConfiguration();
    if constexpr (fw::feature::syslog)
        if (!config.en_syslog && !config.syslog_log_page)
            fw::logging::stop();
    initPowerAfterSettings();

    // A hardware reset from the EN pin is reported as a power-on reset. Force
    // the soft-AP on for this boot only so the device stays reachable, while
    // keeping the saved WiFi settings untouched (the flag is never saved).
    wifiForceAP = (BootReason == ESP_RST_POWERON || BootReason == ESP_RST_EXT);
    if (wifiForceAP)
        log_d("Hardware reset detected: WiFi AP forced on for this boot");

    initPrimaryI2c();
    Sleep_Activate = config.pwr_sleep_activate;
    PowerOn();

    fw::product::startStorage();
    logBootDiagnostics();
    startStatusLight();
    fw::product::restoreClock();
    pinMode(BOOT_PIN, INPUT_PULLUP);
    statusLightStarted();
    initBoardPins();
    initSecondaryI2c();

    initBootDisplay(BootReason);
    checkFactoryResetButton(BootReason);
    fw::settings::publishSerialSettings();
    initUarts(fw::network::modemClaim());
    if (!fw::board::initializeAdc())
        log_e("ADC owner initialization failed");
    fw::board::initializeDigitalInputs();
    if (!fw::board::initializeTsens())
        log_e("CPU temperature owner initialization failed");
    if (!fw::sensor::initializeSnapshots())
        log_e("Sensor publication initialization failed");
    if (!fw::gnss::initializePositions())
        log_e("Position publication initialization failed");
    initModbus();
    log_d("Free heap: %d", ESP.getHeapSize());
    finishBootDisplay();

    AFSKInitAct = false;
    sendGnssBootCommand();
    fw::power::initActivity(millis(), config.pwr_stanby_delay);

    // Before the tasks: the first attachInterrupt() decides which core serves all
    // GPIO interrupts. With an encoder that is this core, the radio's too.
    // Without one it is core 0, where taskAPRS attaches the radio's, although a
    // pulse sensor of taskSensor on core 1 could attach first.
    startEncoder();
    if (!fw::board::hasEncoder)
        fw::board::installGpioIsrService(0);

    startBootTasks();

    pinMode(BOOT_PIN, INPUT_PULLUP);

    initMaintenanceTimers();

    if (config.gnss_enable)
        curTab = 0;
    else
        curTab = 6;
    setEncoderPage(curTab);
}

void loop()
{
    fw::settings::service();
    serviceMaintenance();
    serviceBuoyHeartbeat();
    vTaskDelay(10 / portTICK_PERIOD_MS);
    serviceInput();
    fw::product::serviceScreen();
    fw::product::serviceStorage();
    servicePowerLifecycle();
}
