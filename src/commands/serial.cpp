#include "commands/serial.h"

#include <Arduino.h>
#include <KISS.h>
#include <cstring>
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "aprs/telemetry_owner.h"
#include "gnss/task.h"
#include "handleATCommand.h"
#include "main.h"
#include "network/aprs_is.h"

unsigned long timerSerial_old;

static constexpr size_t kExternalTncLineCapacity = 300; // Includes the terminating NUL.

// Both consumers finish reading the borrowed strings before returning.
static void acceptExternalTncPacket(const char *call, const char *line, size_t length)
{
    const auto payload = fw::aprs::tnc2Payload(line, length, false);
    // String length can include embedded NULs. Match the C string consumers.
    const uint16_t type = payload.info && !std::memchr(line, 0, payload.info - line)
                              ? pkgType(payload.info, payload.end - payload.info)
                              : 0;
    pkgListUpdate(call, line, type, 1);
    if (config.rf2inet && aprsWriteLine(line))
        status.rf2inet++;
}

void taskSerial(void *pvParameters)
{
    static KissParser serialKiss;
    String raw;
    int c;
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
                if ((src_call != "") && (src_call.length() < 10) && (raw.length() < kExternalTncLineCapacity))
                {
                    acceptExternalTncPacket(src_call.c_str(), raw.c_str(), raw.length());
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
                            if ((src_call != "") && (src_call.length() < 11) && (raw.length() < kExternalTncLineCapacity))
                            {
                                const char *call = src_call.c_str();
                                const char *line = raw.c_str();
                                log_d("Yaesu Packet: CallSign:%s RAW:%s", call, line);
                                acceptExternalTncPacket(call, line, raw.length());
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

void initUarts()
{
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
}
