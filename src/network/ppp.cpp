#include "ppp_control.h"

#ifdef PPPOS
#include "config.h"
#include <PPP.h>
#define PPP_MODEM_APN "internet"
#define PPP_MODEM_PIN "0000" // or NULL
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
#else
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

pppType pppStatus;
long int pppTimeout = 0;

void reservePppUart()
{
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
}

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
            Serial.println(PPP.cmd("AT+QGPSCFG=\"outport\",\"uartdebug\"", 10000)); // Route NMEA output to the debug UART.
            Serial.println(PPP.cmd("AT+QGPSCFG=\"nmeasrc\",0", 10000));             // Disable AT+QGPSGNMEA output.
            Serial.println(PPP.cmd("AT+QGPSCFG=\"gpsnmeatype\",63", 10000));        // Enable all six NMEA sentence types.
            Serial.println(PPP.cmd("AT+QGPSCFG=\"gnssconfig\",1", 10000));          // GPS and BeiDou.
            Serial.println(PPP.cmd("AT+QGPSCFG=\"autogps\",0", 10000));             // Disable GNSS autostart.
            Serial.println(PPP.cmd("AT+QGPSCFG=\"apflash\",1", 10000));             // Enable AP-Flash for faster startup.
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
