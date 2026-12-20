#include "storage/sd.h"

#ifdef SDCARD
#include <Arduino.h>
#include "main.h"
#include "sd_pins.h"
#include <SPI.h>
#include <SD.h>

bool sdCardMounted = false;
bool lastState = true; // Initial state of SD_SW.
// The card detect switch is active low.
// Mount and unmount the card on transitions.
void checkSDCard()
{
    // static bool lastState = digitalRead(SD_SW);
    bool current = (bool)digitalRead(SD_SW);
    if (current == lastState)
        return;

    if (current == LOW && lastState == HIGH) // Card inserted.
    {
        log_d("SD Card Switch Detect LOW");
        if (!sdCardMounted)
        {
            log_d("SD Card insert detected, mounting...");
            while(digitalRead(config.rf_nss_gpio) == LOW || digitalRead(config.rf1_nss_gpio) == LOW) // Wait for both NSS pins to be high.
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
    else if (current == HIGH && lastState == LOW)  // Card removed.
    {
        log_d("SD Card Switch Detect HIGH");
        if (sdCardMounted)
        {
            log_d("SD Card remove detected, unmounting...");
            while(digitalRead(config.rf_nss_gpio) == LOW || digitalRead(config.rf1_nss_gpio) == LOW) // Wait for both NSS pins to be high.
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
