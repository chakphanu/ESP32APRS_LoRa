#include <Arduino.h>
#include <esp_sleep.h>
#include <TinyGPS++.h>
#include "main.h"
#include "board/battery.h"
#include "board/led.h"
#include "board/pmu_bus.h"
#include "board/power.h"
#include "board/power_state.h"
#include "config_persistence.h"

char morse[50];
uint8_t morseState = 0;

void serviceBattery()
{
    VbatRead=true;
    VBat_Flag=false;
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
    if (VbatRead)
    {
        VbatRead = false;
        uint16_t millivolts;
        if (fw::board::readPmuBattery(&millivolts, nullptr))
        {
            VBat = (double)millivolts / 1000;
            VBat_Flag=true;
        }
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
}

#ifdef BUOY
void serviceBuoyHeartbeat()
{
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
}
#endif
